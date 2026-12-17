#include "EspBoatAudio.h"
#include <cstring>
#include <esp_heap_caps.h>



static const int8_t IMA_INDEX_TABLE[16] = {
  -1, -1, -1, -1, 2, 4, 6, 8,
  -1, -1, -1, -1, 2, 4, 6, 8
};

static const int16_t IMA_STEP_TABLE[89] = {
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
  19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
  50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
  130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
  337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
  876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
  2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
  5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
  15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static inline int16_t clipAdpcm16(int32_t x) {
  if (x > 32767) return 32767;
  if (x < -32768) return -32768;
  return (int16_t)x;
}

static inline uint8_t clampAdpcmIndex(int32_t x) {
  if (x < 0) return 0;
  if (x > 88) return 88;
  return (uint8_t)x;
}

static inline int16_t decodeImaNibble(uint8_t nibble, int16_t predictor, uint8_t& index) {
  int32_t step = IMA_STEP_TABLE[index];
  int32_t diff = step >> 3;

  if (nibble & 1) diff += step >> 2;
  if (nibble & 2) diff += step >> 1;
  if (nibble & 4) diff += step;

  int32_t sample = predictor;
  if (nibble & 8) sample -= diff;
  else sample += diff;

  index = clampAdpcmIndex((int32_t)index + IMA_INDEX_TABLE[nibble & 0x0F]);

  return clipAdpcm16(sample);
}



static inline uint16_t rd16(SdFile& f) {
  uint8_t b[2];
  if (f.read(b, 2) != 2) return 0;
  return uint16_t(b[0]) | (uint16_t(b[1]) << 8);
}

static inline uint32_t rd32(SdFile& f) {
  uint8_t b[4];
  if (f.read(b, 4) != 4) return 0;
  return uint32_t(b[0]) |
         (uint32_t(b[1]) << 8) |
         (uint32_t(b[2]) << 16) |
         (uint32_t(b[3]) << 24);
}

static inline uint8_t* allocAudioRam(uint32_t size) {
  if (size == 0) return nullptr;

  uint8_t* p = (uint8_t*)heap_caps_malloc(
    size,
    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
  );

  if (!p) {
    p = (uint8_t*)heap_caps_malloc(
      size,
      MALLOC_CAP_8BIT
    );
  }

  return p;
}

static inline uint8_t* allocAdpcmDecodeBlock(uint16_t samplesPerBlock,
                                             uint16_t bytesPerFrame) {
  uint32_t bytes = (uint32_t)samplesPerBlock * (uint32_t)bytesPerFrame;
  return allocAudioRam(bytes * 2UL); // Two contiguous decoded blocks, one owner.
}

bool EspBoatAudio::begin(uint8_t bclk,
                         uint8_t lrck,
                         uint8_t dout,
                         uint32_t outputRate,
                         i2s_port_t port,
                         int taskCore) {
  outRate = outputRate;
  txChan = nullptr;
  beier = BeierRuntime{};
  beierSecond = BeierRuntime{};

  for (uint8_t i = 0; i < VOICE_COUNT; i++) {
    resetVoiceRuntime(voices[i]);
  }
  
  activeEngineVoice = VOICE_ENGINE_A;
  inactiveEngineVoice = VOICE_ENGINE_B;

  activeAmbientVoice = VOICE_AMBIENT_A;
  inactiveAmbientVoice = VOICE_AMBIENT_B;

  resetVoiceRuntime(preloadedEngine);
  preloadedEngineValid = false;

  mutex = xSemaphoreCreateBinary();
  if (!mutex) return false;
  xSemaphoreGive(mutex);

  sdMutex = xSemaphoreCreateBinary();
  if (!sdMutex) return false;
  xSemaphoreGive(sdMutex);

  renderMutex = xSemaphoreCreateBinary();
  if (!renderMutex) return false;
  xSemaphoreGive(renderMutex);

  i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(port, I2S_ROLE_MASTER);
  chanCfg.dma_desc_num = 12;
  chanCfg.dma_frame_num = 512;
  chanCfg.auto_clear = true;

  if (i2s_new_channel(&chanCfg, &txChan, nullptr) != ESP_OK) {
    txChan = nullptr;
    return false;
  }

  i2s_std_config_t stdCfg = {};
  stdCfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(outRate);
  stdCfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                      I2S_DATA_BIT_WIDTH_16BIT,
                      I2S_SLOT_MODE_STEREO
                    );

  stdCfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  stdCfg.gpio_cfg.bclk = (gpio_num_t)bclk;
  stdCfg.gpio_cfg.ws   = (gpio_num_t)lrck;
  stdCfg.gpio_cfg.dout = (gpio_num_t)dout;
  stdCfg.gpio_cfg.din  = I2S_GPIO_UNUSED;

  stdCfg.gpio_cfg.invert_flags.mclk_inv = false;
  stdCfg.gpio_cfg.invert_flags.bclk_inv = false;
  stdCfg.gpio_cfg.invert_flags.ws_inv   = false;

  if (i2s_channel_init_std_mode(txChan, &stdCfg) != ESP_OK) {
    i2s_del_channel(txChan);
    txChan = nullptr;
    return false;
  }

  if (i2s_channel_enable(txChan) != ESP_OK) {
    i2s_del_channel(txChan);
    txChan = nullptr;
    return false;
  }

  running = true;

  xTaskCreatePinnedToCore(
    audioTaskThunk,
    "BoatAudio",
    12288,
    this,
    5,
    &audioTaskHandle,
    taskCore
  );

  if (audioTaskHandle) Serial.println(F("[AUDIO] EspBoatAudio " ESPBOATAUDIO_VERSION_STRING " | ADPCM cache=2 blocks"));
  return audioTaskHandle != nullptr;
}

void EspBoatAudio::end() {
  running = false;

  if (audioTaskHandle) {
    vTaskDelay(pdMS_TO_TICKS(20));
    vTaskDelete(audioTaskHandle);
    audioTaskHandle = nullptr;
  }

  for (uint8_t i = 0; i < VOICE_COUNT; i++) {
    stopVoice((VoiceId)i);
  }

  freeVoiceBuffer(preloadedEngine);
  resetVoiceRuntime(preloadedEngine);
  preloadedEngineValid = false;

  if (renderMutex) {
    vSemaphoreDelete(renderMutex);
    renderMutex = nullptr;
  }

  if (mutex) {
    vSemaphoreDelete(mutex);
    mutex = nullptr;
  }

  if (sdMutex) {
    vSemaphoreDelete(sdMutex);
    sdMutex = nullptr;
  }

  if (txChan) {
    i2s_channel_disable(txChan);
    i2s_del_channel(txChan);
    txChan = nullptr;
  }
}

void EspBoatAudio::audioTaskThunk(void* arg) {
  static_cast<EspBoatAudio*>(arg)->audioTask();
}

void EspBoatAudio::audioTask() {
  uint32_t out[AUDIO_FRAMES];
  size_t written = 0;
  uint32_t previousUs = 0;
  const uint32_t budgetUs = uint32_t(uint64_t(AUDIO_FRAMES) * 1000000 / outRate);
  while (running) {
    const uint32_t beginUs = micros();
    if (trace.enabled && previousUs) {
      const uint32_t cycle = beginUs - previousUs;
      if (cycle > trace.cycleMaxUs) trace.cycleMaxUs = cycle;
      if (cycle > budgetUs + 1000) ++trace.late;
    }
    #if AUDIO_DIAG_ENABLED
    if (previousUs) {
      uint32_t cycle = beginUs - previousUs;
      if (cycle > diag.cycleMax) diag.cycleMax = cycle;
      if (cycle > budgetUs * 2) { ++diag.slow; diag.lastSlowMs = millis(); }
    }
#endif
    previousUs = beginUs;
    render(out, AUDIO_FRAMES);
    const uint32_t renderUs = micros() - beginUs;
    if (trace.enabled) {
      if (renderUs > trace.renderMaxUs) trace.renderMaxUs = renderUs;
      if (renderUs > budgetUs) { ++trace.renderOver; trace.lastRenderOverMs=millis(); }
    }
    #if AUDIO_DIAG_ENABLED
    ++diag.blocks;
    if (renderUs > diag.renderMax) diag.renderMax = renderUs;
    diag.stackFree = uxTaskGetStackHighWaterMark(nullptr);
    const uint32_t peak = diag.peak;
    if (!peak && diag.active) { ++diag.zeroBlocks; diag.lastZeroMs=millis(); }
#endif
    ++trace.blocks;
    if (txChan) {
      written = 0;
      const uint32_t writeStartUs = micros();
      const esp_err_t err = i2s_channel_write(txChan, out, sizeof(out), &written, portMAX_DELAY);
      if (err != ESP_OK || written != sizeof(out)) ++trace.ioErrors;
#if AUDIO_DIAG_ENABLED
      uint32_t writeUs=micros()-writeStartUs;
      if (writeUs>diag.writeMax) diag.writeMax=writeUs;
      if (err!=ESP_OK || written!=sizeof(out)) ++diag.errors;
#endif
    } else {
      ++trace.ioErrors;
      vTaskDelay(1);
    }
  }
  vTaskDelete(nullptr);
}

void EspBoatAudio::tdgTraceTick() {
  const uint32_t now = millis();
  if (!trace.enabled || now - trace.reportMs < 2000 || !renderMutex) return;
  trace.reportMs = now;
  // No Serial access in the audio task or while holding its mutex.
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  const bool attached = tdg.enabled;
  const uint8_t id = tdg.idle;
  const bool active = voices[id].active;
  const uint32_t generation = voices[id].generation;
  const uint32_t frame = uint32_t(voices[id].posQ16 >> 16);
  const uint32_t length = voices[id].totalFrames;
  const uintptr_t addr = reinterpret_cast<uintptr_t>(voices[id].buffer);
  const float pitch = voices[id].pitch, idleGain = tdg.idleGain, revGain = tdg.revGain;
  const float pmin=trace.pitchMin,pmax=trace.pitchMax,gmin=trace.gainMin,gmax=trace.gainMax;
  trace.pitchMin=4; trace.pitchMax=0; trace.gainMin=6; trace.gainMax=0;
  xSemaphoreGive(renderMutex);
  // Atomically reset period maxima: an audio update cannot be lost between read/reset.
  const uint32_t renderMax = __atomic_exchange_n(&trace.renderMaxUs, 0u, __ATOMIC_RELAXED);
  const uint32_t lockMax = __atomic_exchange_n(&trace.waitMaxUs, 0u, __ATOMIC_RELAXED);
  const uint32_t cycleMax = __atomic_exchange_n(&trace.cycleMaxUs, 0u, __ATOMIC_RELAXED);
  Serial.printf("[TDG-RANGE] ms=%lu pitch=%.4f..%.4f gainSum=%.4f..%.4f\n", (unsigned long)now,pmin,pmax,gmin,gmax);
  Serial.printf("[TDG-MEM] ms=%lu ptr=%p loads=%lu releases=%lu resets=%lu last=%lu@%lu pitch=%.4f idleGain=%.4f revGain=%.4f renderOver=%lu lastOverMs=%lu\n",
    (unsigned long)now, (void*)addr, (unsigned long)trace.loads, (unsigned long)trace.releases,
    (unsigned long)trace.resets, (unsigned long)trace.lastMemoryId, (unsigned long)trace.lastMemoryMs,
    pitch, idleGain, revGain, (unsigned long)trace.renderOver, (unsigned long)trace.lastRenderOverMs);
  Serial.printf("[TDG-AUDIO] ms=%lu grp=%u idle=%u active=%u gen=%lu frame=%lu/%lu blocks=%lu late=%lu lockLate=%lu ioErr=%lu maxRenderUs=%lu maxLockUs=%lu maxCycleUs=%lu invalidRef=%lu stops=%lu lastStop=%lu@%lu\n",
    (unsigned long)now, attached, id, active, (unsigned long)generation,
    (unsigned long)frame, (unsigned long)length, (unsigned long)trace.blocks,
    (unsigned long)trace.late, (unsigned long)trace.waitLate, (unsigned long)trace.ioErrors,
    (unsigned long)renderMax, (unsigned long)lockMax,
    (unsigned long)cycleMax, (unsigned long)trace.invalidRef,
    (unsigned long)trace.stops, (unsigned long)trace.lastStopId, (unsigned long)trace.lastStopMs);
}

void EspBoatAudio::streamTick() {
  if (!sdMutex || !renderMutex) return;

  int8_t bestVoice = -1;
  int8_t bestBlock = -1;
  int bestScore = 9999;

  xSemaphoreTake(renderMutex, portMAX_DELAY);

  for (uint8_t id = 0; id < VOICE_COUNT; id++) {
    Voice& v = voices[id];

    if (!v.active || !v.streaming || v.streamStop) {
      continue;
    }

    uint8_t readyCount = 0;
    int8_t emptyBlock = -1;

    for (uint8_t b = 0; b < STREAM_BLOCK_COUNT; b++) {
      if (v.streamBlockReady[b]) {
        readyCount++;
      } else if (emptyBlock < 0 && v.streamBlock[b]) {
        emptyBlock = b;
      }
    }

    if (emptyBlock < 0) {
      continue;
    }

    int score = readyCount;

    if (score < bestScore) {
      bestScore = score;
      bestVoice = id;
      bestBlock = emptyBlock;
    }
  }

  xSemaphoreGive(renderMutex);

  if (bestVoice < 0 || bestBlock < 0) return;

  Voice& v = voices[bestVoice];

  uint32_t bytesRead = 0;

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  if (!v.file.isOpen()) {
    xSemaphoreGive(sdMutex);
    return;
  }

  uint32_t dataEnd = v.dataStart + v.dataSize;
  uint32_t filePos = v.file.curPosition();

  if (filePos >= dataEnd) {
    if (v.loop) {
      v.file.seekSet(v.dataStart);
      filePos = v.dataStart;
    } else if (v.repeatLeft > 0) {
      v.repeatLeft--;
      v.file.seekSet(v.dataStart);
      filePos = v.dataStart;
    } else {
      xSemaphoreGive(sdMutex);

      xSemaphoreTake(renderMutex, portMAX_DELAY);
      v.streamEOF = true;
      xSemaphoreGive(renderMutex);

      return;
    }
  }

  uint32_t remaining = dataEnd - filePos;

  uint32_t outBytes = 0;

  if (v.codec == CODEC_IMA_ADPCM) {
    uint32_t toRead = v.wavBlockAlign;
    if (toRead > remaining) {
      toRead = remaining;
    }

    if (toRead > 0 && v.streamCompressedBlock[bestBlock]) {
      int r = v.file.read(v.streamCompressedBlock[bestBlock], toRead);
      if (r > 0) {
        uint32_t outFrames = 0;

        if (decodeImaAdpcmMonoBlock(
              v.streamCompressedBlock[bestBlock],
              (uint32_t)r,
              v.streamBlock[bestBlock],
              STREAM_BLOCK_BYTES,
              outBytes,
              outFrames
            )) {
          bytesRead = (uint32_t)r;
        }
      }
    }
  } else {
    uint32_t toRead = STREAM_BLOCK_BYTES;

    if (toRead > remaining) {
      toRead = remaining;
    }

    toRead -= (toRead % v.bytesPerFrame);

    if (toRead > 0) {
      int r = v.file.read(v.streamBlock[bestBlock], toRead);
      if (r > 0) {
        bytesRead = (uint32_t)r;
        bytesRead -= (bytesRead % v.bytesPerFrame);
        outBytes = bytesRead;
      }
    }
  }

  xSemaphoreGive(sdMutex);

  if (bytesRead == 0 || outBytes == 0) {
    return;
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);

  v.streamBlockBytes[bestBlock] = outBytes;
  v.streamBlockReady[bestBlock] = 1;

  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::chainTick()
{
  if (!mutex || !renderMutex) return;

  for (uint8_t id = 0; id < VOICE_COUNT; id++)
  {
    StoredQueueItem next;
    StoredQueueItem savedQueue[VOICE_QUEUE_MAX];

    uint8_t savedCount = 0;
    uint8_t savedIndex = 0;

    bool mustStart = false;

    xSemaphoreTake(renderMutex, portMAX_DELAY);
    xSemaphoreTake(mutex, portMAX_DELAY);

    Voice& v = voices[id];

    if (v.queuePending && v.queueIndex < v.queueCount)
    {
      next = v.queue[v.queueIndex];

      savedCount = v.queueCount;
      savedIndex = v.queueIndex + 1;

      for (uint8_t i = 0; i < VOICE_QUEUE_MAX; i++)
      {
        savedQueue[i] = v.queue[i];
      }

      v.queuePending = false;
      mustStart = true;
    }

    xSemaphoreGive(mutex);
    xSemaphoreGive(renderMutex);

    if (mustStart)
    {
      uint8_t repeat = next.loop ? 0 : next.repeatCount;

      AudioHandle h;
      bool ok = false;

      if (((VoiceId)id == VOICE_ENGINE_A || (VoiceId)id == VOICE_ENGINE_B || (VoiceId)id == VOICE_ENGINE2_A) &&
          strcmp(next.path, "@PRELOADED_ENGINE") == 0)
      {
        if (id != VOICE_ENGINE2_A) {
          activeEngineVoice = (VoiceId)id;
          inactiveEngineVoice = ((VoiceId)id == VOICE_ENGINE_A) ? VOICE_ENGINE_B : VOICE_ENGINE_A;
        }

        h = playPreloadedEngineLoop(true, (VoiceId)id);
        ok = h.valid();

        if (ok)
        {
          setVoiceVolume((VoiceId)id, next.volume);
          setVoicePitch((VoiceId)id, next.pitch);
        }
      }
      else
      {
        h = playVoiceRepeat(
              (VoiceId)id,
              next.path,
              repeat,
              next.volume,
              next.pitch,
              next.priority,
              true
            );

        ok = h.valid();
      }

      xSemaphoreTake(renderMutex, portMAX_DELAY);
      xSemaphoreTake(mutex, portMAX_DELAY);

      Voice& v2 = voices[h.valid() ? h.voice : id];

      v2.queueCount = savedCount;
      v2.queueIndex = savedIndex;

      for (uint8_t i = 0; i < VOICE_QUEUE_MAX; i++)
      {
        v2.queue[i] = savedQueue[i];
      }

      if (ok)
      {
        v2.queuePending = false;
      }
      else
      {
        v2.queuePending = (v2.queueIndex < v2.queueCount);
        v2.active = false;
      }

      xSemaphoreGive(mutex);
      xSemaphoreGive(renderMutex);
    }
  }
}

bool EspBoatAudio::enginePlayLoop(const char* path) {
  return playVoice(activeEngineVoice, path, true, 1.0f, 1.0f, 255).valid();
}

void EspBoatAudio::engineStop() {
  stopVoice(VOICE_ENGINE_A);
  stopVoice(VOICE_ENGINE_B);

  activeEngineVoice = VOICE_ENGINE_A;
  inactiveEngineVoice = VOICE_ENGINE_B;
}

void EspBoatAudio::engineSetPitch(float pitch) {
  setVoicePitch(activeEngineVoice, pitch);
}

void EspBoatAudio::engineSetVolume(float volume) {
  setVoiceVolume(activeEngineVoice, volume);
}

void EspBoatAudio::engineGenericStop(uint32_t durationMs, float targetPitch) {
  voiceGenericStop(activeEngineVoice,durationMs,targetPitch);
}
void EspBoatAudio::voiceGenericStop(VoiceId voice, uint32_t durationMs, float targetPitch) {
  if (voice >= VOICE_COUNT) return;
  if (!mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[voice];

  if (v.active) {
    startFadeNoLock(v, 0.0f, durationMs, true);
    startPitchFadeNoLock(v, targetPitch, durationMs);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

bool EspBoatAudio::ambientPlayLoop(const char* path) {
  return playVoiceStream(activeAmbientVoice, path, true, 1.0f, 1.0f, 200).valid();
}

void EspBoatAudio::ambientStop() {
  stopVoice(VOICE_AMBIENT_A);
  stopVoice(VOICE_AMBIENT_B);

  activeAmbientVoice = VOICE_AMBIENT_A;
  inactiveAmbientVoice = VOICE_AMBIENT_B;
}

void EspBoatAudio::ambientSetVolume(float volume) {
  setVoiceVolume(activeAmbientVoice, volume);
}

EspBoatAudio::AudioHandle EspBoatAudio::playFx(const char* path,
                                               float volume,
                                               uint8_t priority,
                                               float pitch) {
  AudioHandle h;

  if (!path || !mutex) return h;

  int8_t freeSlot = -1;
  uint8_t weakestPriority = 255;
  int8_t weakestSlot = -1;

  xSemaphoreTake(mutex, portMAX_DELAY);

  for (uint8_t i = VOICE_FX0; i <= VOICE_FX3; i++) {
    if (!voices[i].active) {
      freeSlot = i;
      break;
    }

    if (voices[i].priority < weakestPriority) {
      weakestPriority = voices[i].priority;
      weakestSlot = i;
    }
  }

  xSemaphoreGive(mutex);

  if (freeSlot < 0) {
    if (weakestSlot >= 0 && priority >= weakestPriority) {
      freeSlot = weakestSlot;
    } else {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=PRIORITY requested=%u weakest=%u\n",
        (unsigned long)millis(),path,unsigned(priority),unsigned(weakestPriority));
#endif
      return h;
    }
  }

  return playVoice(
    (VoiceId)freeSlot,
    path,
    false,
    volume,
    pitch,
    priority,
    false
  );
}

EspBoatAudio::AudioHandle EspBoatAudio::playFxStream(const char* path,
                                                     float volume,
                                                     uint8_t priority,
                                                     float pitch) {
  AudioHandle h;

  if (!path || !mutex) return h;

  int8_t freeSlot = -1;
  uint8_t weakestPriority = 255;
  int8_t weakestSlot = -1;

  xSemaphoreTake(mutex, portMAX_DELAY);

  for (uint8_t i = VOICE_FX0; i <= VOICE_FX3; i++) {
    if (!voices[i].active) {
      freeSlot = i;
      break;
    }

    if (voices[i].priority < weakestPriority) {
      weakestPriority = voices[i].priority;
      weakestSlot = i;
    }
  }

  xSemaphoreGive(mutex);

  if (freeSlot < 0) {
    if (weakestSlot >= 0 && priority >= weakestPriority) {
      freeSlot = weakestSlot;
    } else {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=PRIORITY requested=%u weakest=%u\n",
        (unsigned long)millis(),path,unsigned(priority),unsigned(weakestPriority));
#endif
      return h;
    }
  }

  return playVoiceStream(
    (VoiceId)freeSlot,
    path,
    false,
    volume,
    pitch,
    priority,
    false
  );
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoiceStreamRepeat(VoiceId id,
                                                              const char* path,
                                                              uint8_t playCount,
                                                              float volume,
                                                              float pitch,
                                                              uint8_t priority,
                                                              bool keepGeneration) {
  if (playCount == 0) {
    return playVoiceStream(id, path, true, volume, pitch, priority, keepGeneration);
  }

  AudioHandle h = playVoiceStream(id, path, false, volume, pitch, priority, keepGeneration);

  if (!h.valid()) {
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  voices[id].repeatLeft = playCount > 1 ? playCount - 1 : 0;
  h.generation = voices[id].generation;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}

EspBoatAudio::AudioHandle EspBoatAudio::playFxRepeat(const char* path,
                                                     uint8_t playCount,
                                                     float volume,
                                                     uint8_t priority,
                                                     float pitch) {
  AudioHandle h;

  if (!path || !mutex) return h;

  int8_t freeSlot = -1;
  uint8_t weakestPriority = 255;
  int8_t weakestSlot = -1;

  xSemaphoreTake(mutex, portMAX_DELAY);

  for (uint8_t i = VOICE_FX0; i <= VOICE_FX3; i++) {
    if (!voices[i].active) {
      freeSlot = i;
      break;
    }

    if (voices[i].priority < weakestPriority) {
      weakestPriority = voices[i].priority;
      weakestSlot = i;
    }
  }

  xSemaphoreGive(mutex);

  if (freeSlot < 0) {
    if (weakestSlot >= 0 && priority >= weakestPriority) {
      freeSlot = weakestSlot;
    } else {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=PRIORITY requested=%u weakest=%u\n",
        (unsigned long)millis(),path,unsigned(priority),unsigned(weakestPriority));
#endif
      return h;
    }
  }

  return playVoiceRepeat(
    (VoiceId)freeSlot,
    path,
    playCount,
    volume,
    pitch,
    priority,
    false
  );
}

EspBoatAudio::AudioHandle EspBoatAudio::playFxRepeatStream(const char* path,
                                                           uint8_t playCount,
                                                           float volume,
                                                           uint8_t priority,
                                                           float pitch) {
  AudioHandle h;

  if (!path || !mutex) return h;

  int8_t freeSlot = -1;
  uint8_t weakestPriority = 255;
  int8_t weakestSlot = -1;

  xSemaphoreTake(mutex, portMAX_DELAY);

  for (uint8_t i = VOICE_FX0; i <= VOICE_FX3; i++) {
    if (!voices[i].active) {
      freeSlot = i;
      break;
    }

    if (voices[i].priority < weakestPriority) {
      weakestPriority = voices[i].priority;
      weakestSlot = i;
    }
  }

  xSemaphoreGive(mutex);

  if (freeSlot < 0) {
    if (weakestSlot >= 0 && priority >= weakestPriority) {
      freeSlot = weakestSlot;
    } else {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=PRIORITY requested=%u weakest=%u\n",
        (unsigned long)millis(),path,unsigned(priority),unsigned(weakestPriority));
#endif
      return h;
    }
  }

  return playVoiceStreamRepeat(
    (VoiceId)freeSlot,
    path,
    playCount,
    volume,
    pitch,
    priority,
    false
  );
}
EspBoatAudio::AudioHandle EspBoatAudio::playFxRepeatAuto(const char* path,
                                                         uint8_t playCount,
                                                         float volume,
                                                         uint8_t priority,
                                                         float pitch)
{
  AudioHandle h;

  if (!path || !sdMutex)
    return h;

  // RAM sounds must remain playable even when the SD cannot be opened.
  if (findCachedSound(path))
    return playFxRepeat(path, playCount, volume, priority, pitch);

  SdFile f;
  Voice info;
  resetVoiceRuntime(info);

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  bool ok = openSdRead(f, path);
  bool parsed = ok ? parseWav(f, info) : false;

  if (ok)
    f.close();

  xSemaphoreGive(sdMutex);

  if (!ok || !parsed) {
#if AUDIO_DIAG_ENABLED
    if (ok) Serial.printf("[FX-REJECT] ms=%lu file=%s reason=WAV_PARSE\n",(unsigned long)millis(),path);
#endif
    return h;
  }

  if (canCacheSound(info.dataSize, info.codec, false))
    return playFxRepeat(path, playCount, volume, priority, pitch);

  return playFxRepeatStream(path, playCount, volume, priority, pitch);
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoiceThen(VoiceId id,
                                                      const char* firstPath,
                                                      const char* nextPath,
                                                      bool nextLoop,
                                                      float volume,
                                                      float pitch,
                                                      uint8_t priority) {
  if (id >= VOICE_COUNT || !firstPath || !nextPath) {
    return AudioHandle{};
  }

  QueueItem items[2];

  items[0].path = firstPath;
  items[0].loop = false;
  items[0].repeatCount = 1;
  items[0].volume = volume;
  items[0].pitch = pitch;
  items[0].priority = priority;

  items[1].path = nextPath;
  items[1].loop = nextLoop;
  items[1].repeatCount = nextLoop ? 0 : 1;
  items[1].volume = volume;
  items[1].pitch = pitch;
  items[1].priority = priority;

  return playVoiceQueue(id, items, 2);
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoiceQueue(
  VoiceId id,
  const QueueItem* items,
  uint8_t count
)
{
  if (id >= VOICE_COUNT || !items || count == 0)
  {
    return AudioHandle{};
  }

  if (count > VOICE_QUEUE_MAX)
  {
    count = VOICE_QUEUE_MAX;
  }

  for (uint8_t i = 0; i < count; i++)
  {
    if (!items[i].path)
    {
      return AudioHandle{};
    }
  }

  uint8_t startIndex = 0;

  AudioHandle h;
  bool started = false;

  while (startIndex < count && !started)
  {
    uint8_t firstRepeat =
      items[startIndex].loop ?
      0 :
      items[startIndex].repeatCount;

    if (firstRepeat == 0 && !items[startIndex].loop)
    {
      firstRepeat = 1;
    }

    if ((id == VOICE_ENGINE_A || id == VOICE_ENGINE_B || id == VOICE_ENGINE2_A) &&
        strcmp(items[startIndex].path, "@PRELOADED_ENGINE") == 0)
    {
      if (id == VOICE_ENGINE_A || id == VOICE_ENGINE) {
        activeEngineVoice = VOICE_ENGINE_A;
        inactiveEngineVoice = VOICE_ENGINE_B;
      } else if (id == VOICE_ENGINE_B) {
        activeEngineVoice = VOICE_ENGINE_B;
        inactiveEngineVoice = VOICE_ENGINE_A;
      }

      h = playPreloadedEngineLoop(false, id);
      started = h.valid();

      if (started)
      {
        setVoiceVolume(id, items[startIndex].volume);
        setVoicePitch(id, items[startIndex].pitch);
      }
    }
    else
    {
      h = playVoiceRepeat(
            id,
            items[startIndex].path,
            firstRepeat,
            items[startIndex].volume,
            items[startIndex].pitch,
            items[startIndex].priority,
            false
          );

      started = h.valid();
    }

    if (!started)
    {
      startIndex++;
    }
  }

  if (!started)
  {
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  v.queueCount = count;
  v.queueIndex = startIndex + 1;
  v.queuePending = false;

  for (uint8_t i = 0; i < count; i++)
  {
    v.queue[i].path[0] = 0;

    if (items[i].path)
    {
      strncpy(
        v.queue[i].path,
        items[i].path,
        sizeof(v.queue[i].path) - 1
      );

      v.queue[i].path[
        sizeof(v.queue[i].path) - 1
      ] = 0;
    }

    v.queue[i].loop = items[i].loop;

    v.queue[i].repeatCount =
      items[i].loop ?
      0 :
      items[i].repeatCount;

    if (v.queue[i].repeatCount == 0 &&
        !items[i].loop)
    {
      v.queue[i].repeatCount = 1;
    }

    v.queue[i].volume = items[i].volume;
    v.queue[i].pitch = items[i].pitch;
    v.queue[i].priority = items[i].priority;
  }

  for (uint8_t i = count; i < VOICE_QUEUE_MAX; i++)
  {
    v.queue[i].path[0] = 0;
    v.queue[i].loop = false;
    v.queue[i].repeatCount = 1;
    v.queue[i].volume = 1.0f;
    v.queue[i].pitch = 1.0f;
    v.queue[i].priority = 1;
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}

bool EspBoatAudio::isVoiceQueueDone(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return true;

  xSemaphoreTake(mutex, portMAX_DELAY);

  bool done = voices[id].queueCount == 0 ||
              voices[id].queueIndex >= voices[id].queueCount;

  xSemaphoreGive(mutex);

  return done;
}

bool EspBoatAudio::preloadEngineLoop(const char* path,
                                     float volume,
                                     float pitch,
                                     uint8_t priority) {
  if (!path || !mutex || !renderMutex) {
    return false;
  }

  Voice loaded;
  resetVoiceRuntime(loaded);

  loaded.loop = true;
  loaded.streaming = false;
  loaded.priority = priority;
  loaded.volume = constrain(volume, 0.0f, 2.0f);
  loaded.baseVolume = loaded.volume;
  loaded.pitch = constrain(pitch, 0.10f, 4.0f);

  if (!openWav(loaded, path)) {
    freeVoiceBuffer(loaded);
    return false;
  }

  updateStep(loaded);
  loaded.active = false;
  loaded.ownsBuffer = true;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  freeVoiceBuffer(preloadedEngine);
  resetVoiceRuntime(preloadedEngine);

  preloadedEngine.active = false;
  preloadedEngine.loop = true;
  preloadedEngine.repeatLeft = 0;
  preloadedEngine.streaming = false;
  preloadedEngine.streamStop = false;
  preloadedEngine.streamEOF = false;
  preloadedEngine.stereo = loaded.stereo;
  preloadedEngine.codec = loaded.codec;
  preloadedEngine.priority = loaded.priority;
  preloadedEngine.volume = loaded.volume;
  preloadedEngine.baseVolume = loaded.volume;
  preloadedEngine.pitch = loaded.pitch;
  preloadedEngine.sampleRate = loaded.sampleRate;
  preloadedEngine.dataStart = loaded.dataStart;
  preloadedEngine.dataSize = loaded.dataSize;
  preloadedEngine.totalFrames = loaded.totalFrames;
  preloadedEngine.bytesPerFrame = loaded.bytesPerFrame;
  preloadedEngine.wavBlockAlign = loaded.wavBlockAlign;
  preloadedEngine.adpcmSamplesPerBlock = loaded.adpcmSamplesPerBlock;
  preloadedEngine.posQ16 = 0;
  preloadedEngine.stepQ16 = loaded.stepQ16;
  preloadedEngine.buffer = loaded.buffer;
  preloadedEngine.ownsBuffer = true;

  loaded.buffer = nullptr;

  preloadedEngineValid = true;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return true;
}

EspBoatAudio::AudioHandle EspBoatAudio::playPreloadedEngineLoop(bool keepGeneration, VoiceId target) {
  if (target == VOICE_COUNT) target = activeEngineVoice;
  if (target >= VOICE_COUNT) return AudioHandle{};
  if (!preloadedEngineValid || !mutex || !renderMutex) {
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[target];

  uint32_t oldGeneration = v.generation;

  freeVoiceBuffer(v);
  resetVoiceRuntime(v);

  if (keepGeneration) {
    v.generation = oldGeneration;
  } else {
    v.generation = oldGeneration + 1;
  }

  v.active = true;
  v.loop = true;
  v.repeatLeft = 0;
  v.streaming = false;
  v.streamStop = false;
  v.streamEOF = false;
  v.stereo = preloadedEngine.stereo;
  v.codec = preloadedEngine.codec;
  v.priority = preloadedEngine.priority;
  v.volume = preloadedEngine.volume;
  v.baseVolume = preloadedEngine.volume;
  v.pitch = preloadedEngine.pitch;
  v.sampleRate = preloadedEngine.sampleRate;
  v.dataStart = preloadedEngine.dataStart;
  v.dataSize = preloadedEngine.dataSize;
  v.totalFrames = preloadedEngine.totalFrames;
  v.bytesPerFrame = preloadedEngine.bytesPerFrame;
  v.wavBlockAlign = preloadedEngine.wavBlockAlign;
  v.adpcmSamplesPerBlock = preloadedEngine.adpcmSamplesPerBlock;
  v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.stepQ16 = preloadedEngine.stepQ16;

  v.buffer = preloadedEngine.buffer;
  if (trace.enabled) { ++trace.loads; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.ownsBuffer = false;

  strncpy(v.currentPath, "@PRELOADED_ENGINE", sizeof(v.currentPath) - 1);
  v.currentPath[sizeof(v.currentPath) - 1] = 0;

  if (v.codec == CODEC_IMA_ADPCM) {
    v.decodedBlock = allocAdpcmDecodeBlock(
                       v.adpcmSamplesPerBlock,
                       v.bytesPerFrame
                     );

    if (!v.decodedBlock) {
      freeVoiceBuffer(v);
      resetVoiceRuntime(v);

      xSemaphoreGive(mutex);
      xSemaphoreGive(renderMutex);

      return AudioHandle{};
    }

    v.decodedBlockIndex = 0xFFFFFFFFUL;
    v.decodedBlockBytes = 0;
    v.decodedBlockFrames = 0;
  v.decodedAltIndex = 0xFFFFFFFFUL;
  v.decodedAltFrames = 0;
  v.decodedLastSlot = 1;
  }

  AudioHandle h;
  h.voice = target;
  h.generation = v.generation;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}
void EspBoatAudio::printVoicesStatus(uint8_t engineSystem, bool doubleEngine)
{
  if (!mutex || !renderMutex) return;
  static const char* const names[] = {
    "ENGINE_A", "ENGINE_B", "AMBI_A", "AMBI_B", "BRIDGE",
    "RAIN", "THUNDER", "RANDOM_A", "RANDOM_B", "ANCHOR", "ALARM",
    "FX0", "FX1", "FX2", "FX3", "TDG_TURBO", "TDG_FAN",
    "TDG_JAKE", "TDG_KNOCK", "TDG_WGATE",
    "BEIER_ACCEL", "BEIER_DECEL", "BEIER_STOP", "TDG_CHARGER",
    "ENGINE2_A", "ENGINE2_B", "BEIER2_ACCEL", "BEIER2_DECEL", "BEIER2_STOP"
  };
  static_assert(sizeof(names) / sizeof(names[0]) == VOICE_COUNT,
                "Update debug names when adding voices");
  struct Snapshot {
    bool active, streaming;
    unsigned priority;
    float volume, pitch;
    uint32_t posMs, lenMs;
    char path[sizeof(voices[0].currentPath)];
  };
  Snapshot* rows = static_cast<Snapshot*>(calloc(VOICE_COUNT, sizeof(Snapshot)));
  if (!rows) { Serial.println(F("[AUDIO DEBUG] Snapshot allocation failed")); return; }
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);
  for (uint8_t i = 0; i < VOICE_COUNT; ++i) {
    const Voice& v = voices[i];
    Snapshot& r = rows[i];
    r.active = v.active;
    if (!r.active) continue;
    r.streaming = v.streaming; r.priority = v.priority;
    r.volume = v.volume; r.pitch = v.pitch;
    r.posMs = v.sampleRate ? uint32_t(((v.posQ16 >> 16) * uint64_t(1000)) / v.sampleRate) : 0;
    r.lenMs = v.sampleRate ? uint32_t((uint64_t(v.totalFrames) * 1000) / v.sampleRate) : 0;
    memcpy(r.path, v.currentPath, sizeof(r.path));
    r.path[sizeof(r.path) - 1] = 0;
  }
  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
  Serial.println(F("─────── AUDIO VOICES ───────"));
  for (uint8_t i = 0; i < VOICE_COUNT; ++i) {
    const bool tdg = (i >= VOICE_TDG_TURBO && i <= VOICE_TDG_WASTEGATE) || i == VOICE_TDG_CHARGER;
    const bool beier = (i >= VOICE_BEIER_ACCEL && i <= VOICE_BEIER_STOP) ||
                       (i >= VOICE_BEIER2_ACCEL && i <= VOICE_BEIER2_STOP);
    const bool second = i >= VOICE_ENGINE2_A && i <= VOICE_BEIER2_STOP;
    if (engineSystem != 255 && ((tdg && engineSystem != 2) ||
        (beier && engineSystem != 1) || (second && (!doubleEngine || engineSystem == 2)))) continue;
    const Snapshot& r = rows[i];
    Serial.printf("%-11s : %s", names[i], r.active ? "ON " : "OFF");
    if (r.active) Serial.printf(" | %-6s | prio=%u | vol=%.2f | pitch=%.2f | %lu/%lu ms | %s",
      r.streaming ? "STREAM" : "RAM", r.priority, double(r.volume), double(r.pitch),
      (unsigned long)r.posMs, (unsigned long)r.lenMs, r.path[0] ? r.path : "-");
    Serial.println();
  }
  free(rows);
  Serial.println(F("────────────────────────────"));
}

void EspBoatAudio::stopFx(uint8_t fxIndex) {
  if (fxIndex > 3) return;
  stopVoice((VoiceId)(VOICE_FX0 + fxIndex));
}

void EspBoatAudio::stopAllFx() {
  for (uint8_t i = 0; i < 4; i++) {
    stopFx(i);
  }
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoice(VoiceId id,
                                                  const char* path,
                                                  bool loop,
                                                  float volume,
                                                  float pitch,
                                                  uint8_t priority,
                                                  bool keepGeneration) {
  if (id >= VOICE_COUNT || !path || !mutex || !renderMutex) {
    return AudioHandle{};
  }

  stopVoice(id);

  Voice loaded;
  resetVoiceRuntime(loaded);

  loaded.loop = loop;
  loaded.streaming = false;
  loaded.priority = priority;
  loaded.volume = constrain(volume, 0.0f, 2.0f);
  loaded.baseVolume = loaded.volume;
  loaded.pitch = constrain(pitch, 0.10f, 4.0f);

CachedFx* cached = findCachedSound(path);

//Serial.printf("[PLAY] %s -> %s\r\n",
 //             path,
    //          cached ? "CACHE" : "SD");

if (cached)
{
  loaded.buffer = cached->buffer;
  loaded.ownsBuffer = false;
  loaded.dataSize = cached->dataSize;
  loaded.totalFrames = cached->totalFrames;
  loaded.bytesPerFrame = cached->bytesPerFrame;
  loaded.wavBlockAlign = cached->wavBlockAlign;
  loaded.adpcmSamplesPerBlock = cached->adpcmSamplesPerBlock;
  loaded.sampleRate = cached->sampleRate;
  loaded.stereo = cached->stereo;
  loaded.codec = cached->codec;
}
else
{
  if (!openWav(loaded, path))
  {
#if AUDIO_DIAG_ENABLED
    Serial.printf("[FX-REJECT] ms=%lu file=%s reason=LOAD_RAM_OR_SD\n",(unsigned long)millis(),path);
#endif
    freeVoiceBuffer(loaded);
    return AudioHandle{};
  }

  loaded.ownsBuffer = true;
}

  if (loaded.codec == CODEC_IMA_ADPCM) {
    if (loaded.stereo || loaded.adpcmSamplesPerBlock == 0 || loaded.wavBlockAlign == 0) {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=ADPCM_METADATA\n",(unsigned long)millis(),path);
#endif
      freeVoiceBuffer(loaded);
      return AudioHandle{};
    }

    loaded.decodedBlock = allocAdpcmDecodeBlock(
                            loaded.adpcmSamplesPerBlock,
                            loaded.bytesPerFrame
                          );

    if (!loaded.decodedBlock) {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[FX-REJECT] ms=%lu file=%s reason=ADPCM_RAM\n",(unsigned long)millis(),path);
#endif
      freeVoiceBuffer(loaded);
      return AudioHandle{};
    }

    loaded.decodedBlockIndex = 0xFFFFFFFFUL;
    loaded.decodedBlockBytes = 0;
    loaded.decodedBlockFrames = 0;
  }

  updateStep(loaded);
  loaded.active = true;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];

  uint32_t oldGeneration = v.generation;

  freeVoiceBuffer(v);
  resetVoiceRuntime(v);

  if (keepGeneration) {
    v.generation = oldGeneration;
  } else {
    v.generation = oldGeneration + 1;
  }

  v.active = loaded.active;
  v.loop = loaded.loop;
  v.repeatLeft = loaded.repeatLeft;
  v.streaming = false;
  v.streamStop = false;
  v.streamEOF = false;
  v.stereo = loaded.stereo;
  v.codec = loaded.codec;
  v.priority = loaded.priority;
  v.volume = loaded.volume;
  v.baseVolume = loaded.volume;
  v.pitch = loaded.pitch;
  v.sampleRate = loaded.sampleRate;
  v.dataStart = loaded.dataStart;
  v.dataSize = loaded.dataSize;
  v.totalFrames = loaded.totalFrames;
  v.bytesPerFrame = loaded.bytesPerFrame;
  v.wavBlockAlign = loaded.wavBlockAlign;
  v.adpcmSamplesPerBlock = loaded.adpcmSamplesPerBlock;
  v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.stepQ16 = loaded.stepQ16;
  v.buffer = loaded.buffer;
  if (trace.enabled) { ++trace.loads; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.ownsBuffer = loaded.ownsBuffer;
  v.decodedBlock = loaded.decodedBlock;
  v.decodedBlockIndex = loaded.decodedBlockIndex;
  v.decodedBlockBytes = loaded.decodedBlockBytes;
  v.decodedBlockFrames = loaded.decodedBlockFrames;
  v.decodedAltIndex = loaded.decodedAltIndex;
  v.decodedAltFrames = loaded.decodedAltFrames;
  v.decodedLastSlot = loaded.decodedLastSlot;
  strncpy(v.currentPath, path, sizeof(v.currentPath) - 1);
  v.currentPath[sizeof(v.currentPath) - 1] = 0;

  v.streamPath[0] = 0;

  loaded.buffer = nullptr;
  loaded.decodedBlock = nullptr;

  AudioHandle h;
  h.voice = id;
  h.generation = v.generation;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoiceRepeat(VoiceId id,
                                                        const char* path,
                                                        uint8_t playCount,
                                                        float volume,
                                                        float pitch,
                                                        uint8_t priority,
                                                        bool keepGeneration) {
  if (playCount == 0) {
    return playVoice(id, path, true, volume, pitch, priority, keepGeneration);
  }

  AudioHandle h = playVoice(id, path, false, volume, pitch, priority, keepGeneration);

  if (!h.valid()) {
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  voices[id].repeatLeft = playCount > 1 ? playCount - 1 : 0;
  h.generation = voices[id].generation;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}
void EspBoatAudio::setPsramProfile(PsramProfile profile)
{
  psramProfile = profile;

  Serial.printf("[AUDIO] PSRAM profile = %s\r\n",
                profile == PSRAM_PROFILE_8MB ? "8MB" : "2MB");
}

EspBoatAudio::PsramProfile EspBoatAudio::getPsramProfile() const
{
  return psramProfile;
}

uint32_t EspBoatAudio::psramReserveBytes() const
{
  if (psramProfile == PSRAM_PROFILE_8MB)
    return 1024UL * 1024UL;   // réserve 1 MB

  return 640UL * 1024UL;      // réserve prudente 2 MB
}

uint32_t EspBoatAudio::maxRamSoundBytes(AudioCodec codec) const
{
  if (psramProfile == PSRAM_PROFILE_8MB)
  {
    if (codec == CODEC_IMA_ADPCM)
      return 4UL * 1024UL * 1024UL;

    return 2UL * 1024UL * 1024UL;
  }

  if (codec == CODEC_IMA_ADPCM)
    return 512UL * 1024UL;

  return 200UL * 1024UL;
}

bool EspBoatAudio::canCacheSound(uint32_t dataBytes,
                                 AudioCodec codec,
                                 bool pinned) const
{
  if (dataBytes == 0)
    return false;

  uint32_t freePsram = ESP.getFreePsram();
  uint32_t reserve   = psramReserveBytes();

  if (freePsram <= reserve)
    return false;

  if ((freePsram - reserve) < dataBytes)
    return false;

  if (pinned)
    return true;

  return dataBytes <= maxRamSoundBytes(codec);
}


int8_t EspBoatAudio::findFxCache(const char* path)
{
  if (!path)
    return -1;

  for (uint8_t i = 0; i < FX_CACHE_COUNT; i++)
  {
    if (fxCache[i].valid && strcasecmp(fxCache[i].path, path) == 0)
    {
      fxCache[i].lastUseMs = millis();
      fxCache[i].useCount++;
      return i;
    }
  }

  return -1;
}

int8_t EspBoatAudio::findEngineFxCache(const char* path)
{
  if (!path)
    return -1;

  for (uint8_t i = 0; i < ENGINE_FX_CACHE_COUNT; i++)
  {
    if (engineFxCache[i].valid && strcasecmp(engineFxCache[i].path, path) == 0)
    {
      engineFxCache[i].lastUseMs = millis();
      engineFxCache[i].useCount++;
      return i;
    }
  }

  return -1;
}

EspBoatAudio::CachedFx* EspBoatAudio::findCachedSound(const char* path)
{
  if (!path)
    return nullptr;

  int8_t fx = findFxCache(path);
  if (fx >= 0)
    return &fxCache[fx];

  int8_t eng = findEngineFxCache(path);
  if (eng >= 0)
    return &engineFxCache[eng];

  return nullptr;
}


bool EspBoatAudio::preloadToCache(const char* path,
                                  bool pinned,
                                  CachedFx* cache,
                                  uint8_t cacheCount,
                                  const char* tag)
{
  if (!path || !mutex || !renderMutex || !sdMutex || !cache || cacheCount == 0)
    return false;

  for (uint8_t i = 0; i < cacheCount; i++)
  {
    if (cache[i].valid && strcasecmp(cache[i].path, path) == 0)
    {
      if (pinned)
        cache[i].pinned = true;

      cache[i].lastUseMs = millis();
      cache[i].useCount++;

      return true;
    }
  }

  int8_t slot = -1;

  for (uint8_t i = 0; i < cacheCount; i++)
  {
    if (!cache[i].valid)
    {
      slot = i;
      break;
    }
  }

  if (slot < 0)
  {
    Serial.print(tag);
    Serial.print(F(" plein : "));
    Serial.println(path);
    return false;
  }

  SdFile test;
  Voice info;
  resetVoiceRuntime(info);

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  bool ok = openSdRead(test, path);
  bool parsed = ok ? parseWav(test, info) : false;

  if (ok)
    test.close();

  xSemaphoreGive(sdMutex);

  if (!ok || !parsed)
  {
    Serial.print(tag);
    Serial.print(F(" WAV invalide : "));
    Serial.println(path);
    return false;
  }

  if (!canCacheSound(info.dataSize, info.codec, pinned))
  {
    Serial.print(tag);
    Serial.print(F(" skip PSRAM : "));
    Serial.println(path);
    return false;
  }

  Voice loaded;
  resetVoiceRuntime(loaded);

  if (!openWav(loaded, path))
  {
    freeVoiceBuffer(loaded);
    return false;
  }

  cache[slot].buffer = loaded.buffer;
  cache[slot].dataSize = loaded.dataSize;
  cache[slot].totalFrames = loaded.totalFrames;
  cache[slot].bytesPerFrame = loaded.bytesPerFrame;
  cache[slot].wavBlockAlign = loaded.wavBlockAlign;
  cache[slot].adpcmSamplesPerBlock = loaded.adpcmSamplesPerBlock;
  cache[slot].sampleRate = loaded.sampleRate;
  cache[slot].stereo = loaded.stereo;
  cache[slot].codec = loaded.codec;
  cache[slot].valid = true;
  cache[slot].pinned = pinned;
  cache[slot].lastUseMs = millis();
  cache[slot].useCount = 1;

  strncpy(cache[slot].path, path, sizeof(cache[slot].path) - 1);
  cache[slot].path[sizeof(cache[slot].path) - 1] = 0;

  loaded.buffer = nullptr;
  loaded.ownsBuffer = false;

  freeVoiceBuffer(loaded);

 // Serial.print(tag);
 // Serial.print(F(" loaded "));
//  if (pinned)
  //  Serial.print(F("[PIN] "));
 // Serial.println(path);

  return true;
}

bool EspBoatAudio::preloadFxCache(const char* path, bool pinned)
{
  return preloadToCache(path,
                        pinned,
                        fxCache,
                        FX_CACHE_COUNT,
                        "[FX CACHE]");
}

bool EspBoatAudio::preloadEngineFxCache(const char* path, bool pinned)
{
  return preloadToCache(path,
                        pinned,
                        engineFxCache,
                        ENGINE_FX_CACHE_COUNT,
                        "[ENGINE CACHE]");
}

bool EspBoatAudio::beierCached(const char* path) {
  if(!path||!renderMutex)return false;
  xSemaphoreTake(renderMutex,portMAX_DELAY);
  bool found=false;
  for(uint8_t i=0;i<ENGINE_FX_CACHE_COUNT;i++)
    if(engineFxCache[i].valid&&engineFxCache[i].buffer&&strcasecmp(engineFxCache[i].path,path)==0){found=true;break;}
  xSemaphoreGive(renderMutex);return found;
}

bool EspBoatAudio::pinFx(const char* path)
{
  return preloadFxCache(path, true);
}



void EspBoatAudio::clearFxCache() {
  for (uint8_t i = 0; i < FX_CACHE_COUNT; i++) {
    if (fxCache[i].valid && fxCache[i].buffer) {
      heap_caps_free(fxCache[i].buffer);
    }

    fxCache[i].path[0] = 0;
    fxCache[i].buffer = nullptr;
    fxCache[i].dataSize = 0;
    fxCache[i].totalFrames = 0;
    fxCache[i].bytesPerFrame = 0;
    fxCache[i].wavBlockAlign = 0;
    fxCache[i].adpcmSamplesPerBlock = 0;
    fxCache[i].sampleRate = 0;
    fxCache[i].stereo = false;
    fxCache[i].codec = CODEC_PCM16;
    fxCache[i].valid = false;
  }
}

uint8_t EspBoatAudio::preloadFxList(const char* const* paths, uint8_t count)
{
  if (!paths || count == 0)
    return 0;

  uint8_t loaded = 0;

  for (uint8_t i = 0; i < count; i++)
  {
    if (!paths[i] || !paths[i][0])
      continue;

    Serial.print(F("[FX CACHE] preload "));
    Serial.print(paths[i]);

    bool ok = preloadFxCache(paths[i]);

    Serial.println(ok ? F(" -> OK") : F(" -> FAIL"));

    if (ok)
      loaded++;
  }

  return loaded;
}

uint8_t EspBoatAudio::preloadFolder(const char* folder)
{
  return preloadFolderPrefix(folder, nullptr);
}
uint8_t EspBoatAudio::preloadFolderPrefix(const char* folder, const char* prefix)
{
  if (!folder || !folder[0] || !sdMutex)
    return 0;

  uint8_t loaded = 0;

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  SdFile dir;
  if (!openSdRead(dir, folder))
  {
    xSemaphoreGive(sdMutex);
    Serial.print(F("[FX CACHE] dossier absent : "));
    Serial.println(folder);
    return 0;
  }

  SdFile entry;

  while (entry.openNext(&dir, O_RDONLY))
  {
    if (entry.isDir())
    {
      entry.close();
      continue;
    }

    char name[96];
    entry.getName(name, sizeof(name));
    entry.close();

    if (!name[0])
      continue;

    if (prefix && prefix[0])
    {
      if (strncmp(name, prefix, strlen(prefix)) != 0)
        continue;
    }

    const char* ext = strrchr(name, '.');
    if (!ext)
      continue;

    if (strcasecmp(ext, ".wav") != 0)
      continue;

    char path[160];
    snprintf(path, sizeof(path), "%s/%s", folder, name);

    xSemaphoreGive(sdMutex);

    //Serial.print(F("[FX CACHE] preload "));
    //Serial.print(path);

    bool ok = preloadFxCache(path);

    Serial.println(ok ? F(" -> OK") : F(" -> FAIL"));

    if (ok)
      loaded++;

    xSemaphoreTake(sdMutex, portMAX_DELAY);
  }

  dir.close();

  xSemaphoreGive(sdMutex);

  return loaded;
}

EspBoatAudio::AudioHandle EspBoatAudio::playVoiceStream(VoiceId id,
                                                        const char* path,
                                                        bool loop,
                                                        float volume,
                                                        float pitch,
                                                        uint8_t priority,
                                                        bool keepGeneration) {
  if (id >= VOICE_COUNT || !path || !mutex || !renderMutex || !sdMutex) {
#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=0 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  stopVoice(id);

  uint8_t* b0 =
    (uint8_t*)heap_caps_malloc(
      STREAM_BLOCK_BYTES,
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

  uint8_t* b1 =
    (uint8_t*)heap_caps_malloc(
      STREAM_BLOCK_BYTES,
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

  if (!b0) {
    b0 =
      (uint8_t*)heap_caps_malloc(
        STREAM_BLOCK_BYTES,
        MALLOC_CAP_8BIT
      );
  }

  if (!b1) {
    b1 =
      (uint8_t*)heap_caps_malloc(
        STREAM_BLOCK_BYTES,
        MALLOC_CAP_8BIT
      );
  }

  if (!b0 || !b1) {
    if (b0) heap_caps_free(b0);
    if (b1) heap_caps_free(b1);
#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=1 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];

  uint32_t oldGeneration = v.generation;

  resetVoiceRuntime(v);

  if (keepGeneration) {
    v.generation = oldGeneration;
  } else {
    v.generation = oldGeneration + 1;
  }

  v.loop = loop;
  v.streaming = true;
  v.priority = priority;
  v.volume = constrain(volume, 0.0f, 2.0f);
  v.baseVolume = v.volume;
  v.pitch = constrain(pitch, 0.10f, 4.0f);

  v.streamBlock[0] = b0;
  v.streamBlock[1] = b1;
  v.streamBlockReady[0] = 0;
  v.streamBlockReady[1] = 0;
  v.streamBlockBytes[0] = 0;
  v.streamBlockBytes[1] = 0;
  v.streamPlayBlock = 0;
  v.streamPlayOffset = 0;

  strncpy(v.streamPath, path, sizeof(v.streamPath) - 1);
  v.streamPath[sizeof(v.streamPath) - 1] = 0;
  
  strncpy(v.currentPath, path, sizeof(v.currentPath) - 1);
  v.currentPath[sizeof(v.currentPath) - 1] = 0;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  bool opened = openSdRead(v.file, path);

  if (!opened) {
    xSemaphoreGive(sdMutex);

    xSemaphoreTake(renderMutex, portMAX_DELAY);
    xSemaphoreTake(mutex, portMAX_DELAY);
    freeVoiceBuffer(v);
    resetVoiceRuntime(v);
    xSemaphoreGive(mutex);
    xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=2 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  bool parsed = parseWav(v.file, v);

  if (!parsed) {
    v.file.close();
    xSemaphoreGive(sdMutex);

    xSemaphoreTake(renderMutex, portMAX_DELAY);
    xSemaphoreTake(mutex, portMAX_DELAY);
    freeVoiceBuffer(v);
    resetVoiceRuntime(v);
    xSemaphoreGive(mutex);
    xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=3 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  if (v.codec == CODEC_IMA_ADPCM) {
    if (v.adpcmSamplesPerBlock == 0 || v.wavBlockAlign == 0) {
      v.file.close();
      xSemaphoreGive(sdMutex);

      xSemaphoreTake(renderMutex, portMAX_DELAY);
      xSemaphoreTake(mutex, portMAX_DELAY);
      freeVoiceBuffer(v);
      resetVoiceRuntime(v);
      xSemaphoreGive(mutex);
      xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=4 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
      return AudioHandle{};
    }

    uint32_t decodedBytes = (uint32_t)v.adpcmSamplesPerBlock * v.bytesPerFrame;
    if (decodedBytes > STREAM_BLOCK_BYTES || v.wavBlockAlign > STREAM_BLOCK_BYTES) {
      v.file.close();
      xSemaphoreGive(sdMutex);

      xSemaphoreTake(renderMutex, portMAX_DELAY);
      xSemaphoreTake(mutex, portMAX_DELAY);
      freeVoiceBuffer(v);
      resetVoiceRuntime(v);
      xSemaphoreGive(mutex);
      xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=5 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
      return AudioHandle{};
    }

    for (uint8_t b = 0; b < STREAM_BLOCK_COUNT; b++) {
      v.streamCompressedBlock[b] =
        (uint8_t*)heap_caps_malloc(
          STREAM_BLOCK_BYTES,
          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );

      if (!v.streamCompressedBlock[b]) {
        v.streamCompressedBlock[b] =
          (uint8_t*)heap_caps_malloc(
            STREAM_BLOCK_BYTES,
            MALLOC_CAP_8BIT
          );
      }

      if (!v.streamCompressedBlock[b]) {
        v.file.close();
        xSemaphoreGive(sdMutex);

        xSemaphoreTake(renderMutex, portMAX_DELAY);
        xSemaphoreTake(mutex, portMAX_DELAY);
        freeVoiceBuffer(v);
        resetVoiceRuntime(v);
        xSemaphoreGive(mutex);
        xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=6 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
        return AudioHandle{};
      }
    }
  }

  bool seekOk = v.file.seekSet(v.dataStart);

  if (!seekOk) {
    v.file.close();
    xSemaphoreGive(sdMutex);

    xSemaphoreTake(renderMutex, portMAX_DELAY);
    xSemaphoreTake(mutex, portMAX_DELAY);
    freeVoiceBuffer(v);
    resetVoiceRuntime(v);
    xSemaphoreGive(mutex);
    xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=7 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  for (uint8_t b = 0; b < STREAM_BLOCK_COUNT; b++) {
    uint32_t dataEnd = v.dataStart + v.dataSize;
    uint32_t filePos = v.file.curPosition();

    if (filePos >= dataEnd) {
      if (v.loop) {
        v.file.seekSet(v.dataStart);
        filePos = v.dataStart;
      } else {
        break;
      }
    }

    uint32_t remaining = dataEnd - filePos;

    if (v.codec == CODEC_IMA_ADPCM) {
      uint32_t toRead = v.wavBlockAlign;
      if (toRead > remaining) {
        toRead = remaining;
      }

      if (toRead == 0 || !v.streamCompressedBlock[b]) {
        break;
      }

      int r = v.file.read(v.streamCompressedBlock[b], toRead);

      if (r <= 0) {
        break;
      }

      uint32_t outBytes = 0;
      uint32_t outFrames = 0;

      if (!decodeImaAdpcmMonoBlock(
            v.streamCompressedBlock[b],
            (uint32_t)r,
            v.streamBlock[b],
            STREAM_BLOCK_BYTES,
            outBytes,
            outFrames
          )) {
        break;
      }

      v.streamCompressedBlockBytes[b] = (uint32_t)r;
      v.streamBlockBytes[b] = outBytes;
      v.streamBlockReady[b] = 1;
    } else {
      uint32_t toRead = STREAM_BLOCK_BYTES;

      if (toRead > remaining) {
        toRead = remaining;
      }

      toRead -= (toRead % v.bytesPerFrame);

      if (toRead == 0) {
        break;
      }

      int r = v.file.read(v.streamBlock[b], toRead);

      if (r <= 0) {
        break;
      }

      uint32_t got = (uint32_t)r;
      got -= (got % v.bytesPerFrame);

      if (got == 0) {
        break;
      }

      v.streamBlockBytes[b] = got;
      v.streamBlockReady[b] = 1;
    }
  }

  xSemaphoreGive(sdMutex);

  if (!v.streamBlockReady[0] && !v.streamBlockReady[1]) {
    xSemaphoreTake(sdMutex, portMAX_DELAY);
    if (v.file.isOpen()) v.file.close();
    xSemaphoreGive(sdMutex);

    xSemaphoreTake(renderMutex, portMAX_DELAY);
    xSemaphoreTake(mutex, portMAX_DELAY);
    freeVoiceBuffer(v);
    resetVoiceRuntime(v);
    xSemaphoreGive(mutex);
    xSemaphoreGive(renderMutex);

#if AUDIO_DIAG_ENABLED
    Serial.printf("[STREAM-REJECT] ms=%lu stage=8 voice=%u file=%s\n",(unsigned long)millis(),unsigned(id),path?path:"(null)");
#endif
    return AudioHandle{};
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  v.active = true;
  v.streamEOF = false;
  v.streamStop = false;
  v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }

  updateStep(v);   // IMPORTANT : tient compte de sampleRate/outRate/pitch

  v.streamPlayBlock = v.streamBlockReady[0] ? 0 : 1;
  v.streamPlayOffset = 0;

  AudioHandle h;
  h.voice = id;
  h.generation = v.generation;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}


EspBoatAudio::AudioHandle EspBoatAudio::playFxAuto(const char* path,
                                                   float volume,
                                                   uint8_t priority,
                                                   float pitch)
{
  AudioHandle h;

  if (!path || !sdMutex) {
#if AUDIO_DIAG_ENABLED
    Serial.printf("[FX-REJECT] ms=%lu reason=ARG_OR_SD_MUTEX\n",(unsigned long)millis());
#endif
    return h;
  }

  // RAM sounds must remain playable even when the SD cannot be opened.
  if (findCachedSound(path))
    return playFx(path, volume, priority, pitch);

  SdFile f;
  Voice info;
  resetVoiceRuntime(info);

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  bool ok = openSdRead(f, path);
  bool parsed = ok ? parseWav(f, info) : false;

  if (ok)
    f.close();

  xSemaphoreGive(sdMutex);

  if (!ok || !parsed) {
#if AUDIO_DIAG_ENABLED
    if (ok) Serial.printf("[FX-REJECT] ms=%lu file=%s reason=WAV_PARSE\n",(unsigned long)millis(),path);
#endif
    return h;
  }

  const bool ram=canCacheSound(info.dataSize, info.codec, false);
#if AUDIO_DIAG_ENABLED
  Serial.printf("[FX-PROBE] ms=%lu file=%s bytes=%lu codec=%u frames=%lu rate=%lu route=%s\n",
    (unsigned long)millis(),path,(unsigned long)info.dataSize,unsigned(info.codec),
    (unsigned long)info.totalFrames,(unsigned long)info.sampleRate,ram?"RAM":"STREAM");
#endif
  h=ram?playFx(path,volume,priority,pitch):playFxStream(path,volume,priority,pitch);
#if AUDIO_DIAG_ENABLED
  Serial.printf("[FX-END] ms=%lu file=%s valid=%u voice=%d gen=%lu\n",
    (unsigned long)millis(),path,unsigned(h.valid()),int(h.voice),(unsigned long)h.generation);
#endif
  return h;
}

EspBoatAudio::AudioHandle EspBoatAudio::playFxAutoCached(const char* path,
                                                         float volume,
                                                         uint8_t priority,
                                                         float pitch)
{
  AudioHandle h;

  if (!path || !sdMutex)
    return h;

  if (findCachedSound(path))
    return playFx(path, volume, priority, pitch);

  SdFile f;
  Voice info;
  resetVoiceRuntime(info);

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  bool ok = openSdRead(f, path);
  bool parsed = ok ? parseWav(f, info) : false;

  if (ok)
    f.close();

  xSemaphoreGive(sdMutex);

  if (!ok || !parsed)
    return h;

  if (canCacheSound(info.dataSize, info.codec, false))
  {
    if (preloadFxCache(path, false))
      return playFx(path, volume, priority, pitch);
  }

  return playFxStream(path, volume, priority, pitch);
}

void EspBoatAudio::stopVoice(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];

  if (tdg.enabled && tdg.member[id]) {
    ++trace.stops; trace.lastStopId = id; trace.lastStopMs = millis();
    tdg.enabled = false;
  }
  v.active = false;
  v.streamStop = true;
  v.queuePending = false;
  v.queueCount = 0;
  v.queueIndex = 0;
  v.fading = false;
  v.stopAfterFade = false;
  v.pitchFading = false;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  if (sdMutex) {
    xSemaphoreTake(sdMutex, portMAX_DELAY);
    if (v.file.isOpen()) {
      v.file.close();
    }
    xSemaphoreGive(sdMutex);
  }

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  freeVoiceBuffer(v);
  resetVoiceRuntime(v);

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::requestVoiceStop(VoiceId id)
{
  if (id >= VOICE_COUNT || !mutex || !renderMutex)
    return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  voices[id].stopRequested = true;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::setVoiceVolume(VoiceId id, float volume) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  voices[id].baseVolume = constrain(volume, 0.0f, 2.0f);

  if (!voices[id].fading) {
    voices[id].volume = voices[id].baseVolume;
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::setVoicePitch(VoiceId id, float pitch) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  voices[id].pitch = constrain(pitch, 0.10f, 4.0f);
  voices[id].pitchFading = false;

  if (!voices[id].streaming) {
    updateStep(voices[id]);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::setMasterVolume(float volume) {
  if (!mutex) return;

  xSemaphoreTake(mutex, portMAX_DELAY);
  masterVolume = constrain(volume, 0.0f, 2.0f);
  xSemaphoreGive(mutex);
}

void EspBoatAudio::startFadeNoLock(Voice& v,
                                   float targetVolume,
                                   uint32_t durationMs,
                                   bool stopAtEnd) {
  targetVolume = constrain(targetVolume, 0.0f, 2.0f);

  if (durationMs == 0) {
    v.volume = targetVolume;
    v.fading = false;

    if (stopAtEnd) {
      v.active = false;
      v.stopAfterFade = false;
    }

    return;
  }

  v.fadeStartVolume = v.volume;
  v.fadeTargetVolume = targetVolume;
  v.fadeStartMs = millis();
  v.fadeDurationMs = durationMs;
  v.fading = true;
  v.stopAfterFade = stopAtEnd;
}

void EspBoatAudio::startPitchFadeNoLock(Voice& v,
                                        float targetPitch,
                                        uint32_t durationMs) {
  targetPitch = constrain(targetPitch, 0.10f, 4.0f);

  if (durationMs == 0) {
    v.pitch = targetPitch;
    v.pitchFading = false;
    if (!v.streaming) updateStep(v);
    return;
  }

  v.pitchFadeStart = v.pitch;
  v.pitchFadeTarget = targetPitch;
  v.pitchFadeStartMs = millis();
  v.pitchFadeDurationMs = durationMs;
  v.pitchFading = true;
}

void EspBoatAudio::fadeVoice(VoiceId id, float targetVolume, uint32_t durationMs) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[id].active) {
    startFadeNoLock(voices[id], targetVolume, durationMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::fadeOutAndStop(VoiceId id, uint32_t durationMs) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[id].active) {
    startFadeNoLock(voices[id], 0.0f, durationMs, true);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::duckVoice(VoiceId id, float factor, uint32_t attackMs) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  factor = constrain(factor, 0.0f, 1.0f);

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[id].active) {
    startFadeNoLock(voices[id], voices[id].baseVolume * factor, attackMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::unduckVoice(VoiceId id, uint32_t releaseMs) {
  if (id >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[id].active) {
    startFadeNoLock(voices[id], voices[id].baseVolume, releaseMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::duck(AudioHandle h, float factor, uint32_t attackMs) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex || !renderMutex) return;

  factor = constrain(factor, 0.0f, 1.0f);

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  if (v.active && v.generation == h.generation) {
    startFadeNoLock(v, v.baseVolume * factor, attackMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::unduck(AudioHandle h, uint32_t releaseMs) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex || !renderMutex) return;

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  if (v.active && v.generation == h.generation) {
    startFadeNoLock(v, v.baseVolume, releaseMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

bool EspBoatAudio::isPlaying(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return false;

  xSemaphoreTake(mutex, portMAX_DELAY);
  bool r = voices[id].active;
  xSemaphoreGive(mutex);

  return r;
}

uint32_t EspBoatAudio::positionMillis(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];
  uint32_t frame = uint32_t(v.posQ16 >> 16);
  uint32_t ms = v.sampleRate ? (frame * 1000UL) / v.sampleRate : 0;

  xSemaphoreGive(mutex);

  return ms;
}

uint32_t EspBoatAudio::lengthMillis(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];
  uint32_t ms = v.sampleRate ? (v.totalFrames * 1000UL) / v.sampleRate : 0;

  xSemaphoreGive(mutex);

  return ms;
}

uint32_t EspBoatAudio::positionFrames(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];
  uint32_t frame = v.active ? uint32_t(v.posQ16 >> 16) : 0;
  if (v.totalFrames > 0 && frame >= v.totalFrames) frame %= v.totalFrames;

  xSemaphoreGive(mutex);

  return frame;
}

uint32_t EspBoatAudio::lengthFrames(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  uint32_t frames = voices[id].totalFrames;

  xSemaphoreGive(mutex);

  return frames;
}

uint32_t EspBoatAudio::positionQ16(VoiceId id) {
  if (id >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[id];
  uint32_t q16 = v.active ? uint32_t(v.posQ16 & 0xFFFFFFFFUL) : 0;

  xSemaphoreGive(mutex);

  return q16;
}

bool EspBoatAudio::isPlaying(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return false;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];
  bool r = v.active && (v.generation == h.generation);

  xSemaphoreGive(mutex);

  return r;
}

uint32_t EspBoatAudio::positionMillis(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  uint32_t ms = 0;

  if (v.active && v.generation == h.generation) {
    uint32_t frame = uint32_t(v.posQ16 >> 16);
    ms = v.sampleRate ? (frame * 1000UL) / v.sampleRate : 0;
  }

  xSemaphoreGive(mutex);

  return ms;
}

uint32_t EspBoatAudio::lengthMillis(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  uint32_t ms = 0;

  if (v.generation == h.generation) {
    ms = v.sampleRate ? (v.totalFrames * 1000UL) / v.sampleRate : 0;
  }

  xSemaphoreGive(mutex);

  return ms;
}

uint32_t EspBoatAudio::positionFrames(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];
  uint32_t frame = 0;

  if (v.active && v.generation == h.generation) {
    frame = uint32_t(v.posQ16 >> 16);
    if (v.totalFrames > 0 && frame >= v.totalFrames) frame %= v.totalFrames;
  }

  xSemaphoreGive(mutex);

  return frame;
}

uint32_t EspBoatAudio::lengthFrames(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];
  uint32_t frames = (v.generation == h.generation) ? v.totalFrames : 0;

  xSemaphoreGive(mutex);

  return frames;
}

uint32_t EspBoatAudio::positionQ16(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return 0;

  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];
  uint32_t q16 = 0;

  if (v.active && v.generation == h.generation) {
    q16 = uint32_t(v.posQ16 & 0xFFFFFFFFUL);
  }

  xSemaphoreGive(mutex);

  return q16;
}

uint32_t EspBoatAudio::remainingMillis(AudioHandle h) {
  uint32_t len = lengthMillis(h);
  uint32_t pos = positionMillis(h);

  if (pos >= len) return 0;
  return len - pos;
}

bool EspBoatAudio::inWindow(AudioHandle h, uint32_t startMs, uint32_t endMs) {
  if (!isPlaying(h)) return false;

  uint32_t p = positionMillis(h);

  return p >= startMs && p <= endMs;
}

void EspBoatAudio::stop(AudioHandle h) {
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex) return;

  bool ok = false;

  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[h.voice].generation == h.generation) {
    ok = true;
  }

  xSemaphoreGive(mutex);

  if (ok) {
    stopVoice((VoiceId)h.voice);
  }
}

bool EspBoatAudio::openWav(Voice& v, const char* path) {
  if (!sdMutex) {
#if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=NO_MUTEX file=%s\n",(unsigned long)millis(),path);
#endif
    return false;
  }

  SdFile f;

  xSemaphoreTake(sdMutex, portMAX_DELAY);
  bool opened = openSdRead(f, path);

  if (!opened) {
    xSemaphoreGive(sdMutex);
    #if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=OPEN file=%s heap=%lu psram=%lu\n",(unsigned long)millis(),path,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getFreePsram());
#endif
      return false;
  }

  bool parsed = parseWav(f, v);

  if (!parsed) {
    f.close();
    xSemaphoreGive(sdMutex);
    #if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=WAV_PARSE file=%s heap=%lu psram=%lu\n",(unsigned long)millis(),path,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getFreePsram());
#endif
      return false;
  }

  bool seekOk = f.seekSet(v.dataStart);

  if (!seekOk) {
    f.close();
    xSemaphoreGive(sdMutex);
    #if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=SEEK file=%s heap=%lu psram=%lu\n",(unsigned long)millis(),path,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getFreePsram());
#endif
      return false;
  }

  xSemaphoreGive(sdMutex);

  uint8_t* ram = allocAudioRam(v.dataSize);

  if (!ram) {
    xSemaphoreTake(sdMutex, portMAX_DELAY);
    f.close();
    xSemaphoreGive(sdMutex);
    #if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=SOUND_RAM file=%s heap=%lu psram=%lu\n",(unsigned long)millis(),path,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getFreePsram());
#endif
      return false;
  }

  uint32_t done = 0;

  while (done < v.dataSize) {
    uint32_t remain = v.dataSize - done;
    uint32_t chunk = remain > 4096 ? 4096 : remain;

    xSemaphoreTake(sdMutex, portMAX_DELAY);
    int n = f.read(ram + done, chunk);
#if AUDIO_DIAG_ENABLED
    // Snapshot while holding the SD lock, before any further SD operation.
    const uint8_t readCode = (n <= 0 && storage) ? storage->sdErrorCode() : 0;
    const uint8_t readData = (n <= 0 && storage) ? storage->sdErrorData() : 0;
#endif
    xSemaphoreGive(sdMutex);

    if (n <= 0) {
#if AUDIO_DIAG_ENABLED
      Serial.printf("[SD-READ-CARD] ms=%lu file=%s card=0x%02x/0x%02x bound=%u done=%lu chunk=%lu\n",
        (unsigned long)millis(), path, unsigned(readCode), unsigned(readData),
        unsigned(storage != nullptr), (unsigned long)done, (unsigned long)chunk);
#endif
      heap_caps_free(ram);

      xSemaphoreTake(sdMutex, portMAX_DELAY);
      f.close();
      xSemaphoreGive(sdMutex);

      #if AUDIO_DIAG_ENABLED
      Serial.printf("[SD-READ] ms=%lu file=%s got=%d done=%lu expected=%lu\n",(unsigned long)millis(),path,n,(unsigned long)done,(unsigned long)v.dataSize);
#endif
      #if AUDIO_DIAG_ENABLED
    Serial.printf("[SD-FAIL] ms=%lu reason=READ file=%s heap=%lu psram=%lu\n",(unsigned long)millis(),path,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getFreePsram());
#endif
      return false;
    }

    done += n;
  }

  xSemaphoreTake(sdMutex, portMAX_DELAY);
  f.close();
  xSemaphoreGive(sdMutex);

  v.buffer = ram;
  if (trace.enabled) { ++trace.loads; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.ownsBuffer = true;

  return true;
}

bool EspBoatAudio::parseWav(SdFile& f, Voice& v)
{
  char tag[4];

  if (f.read(tag, 4) != 4) return false;
  if (memcmp(tag, "RIFF", 4) != 0) return false;

  rd32(f); // RIFF size

  if (f.read(tag, 4) != 4) return false;
  if (memcmp(tag, "WAVE", 4) != 0) return false;

  bool gotFmt  = false;
  bool gotData = false;
  bool gotFact = false;

  uint16_t audioFormat = 0;
  uint16_t channels = 0;
  uint32_t sampleRate = 0;
  uint16_t bits = 0;
  uint16_t blockAlign = 0;
  uint16_t samplesPerBlock = 0;
  uint32_t factSamples = 0;

  while (f.available())
  {
    if (f.read(tag, 4) != 4) break;

    uint32_t chunkSize = rd32(f);
    uint32_t chunkData = f.curPosition();
    uint32_t nextChunk = chunkData + chunkSize + (chunkSize & 1);

    if (memcmp(tag, "fmt ", 4) == 0)
    {
      audioFormat = rd16(f);
      channels = rd16(f);
      sampleRate = rd32(f);
      rd32(f);                 // byte rate
      blockAlign = rd16(f);
      bits = rd16(f);

      if (audioFormat == CODEC_IMA_ADPCM && chunkSize >= 20)
      {
        uint16_t cbSize = rd16(f);

        if (cbSize >= 2)
        {
          samplesPerBlock = rd16(f);
        }
      }

      gotFmt = true;
    }
    else if (memcmp(tag, "fact", 4) == 0)
    {
      if (chunkSize >= 4)
      {
        factSamples = rd32(f);
        gotFact = (factSamples > 0);
      }
    }
    else if (memcmp(tag, "data", 4) == 0)
    {
      v.dataStart = chunkData;
      v.dataSize = chunkSize;
      gotData = true;
    }

    f.seekSet(nextChunk);

    // Ne pas sortir avant d'avoir vu tous les chunks utiles possibles.
    // Certains WAV ont fact avant data, d'autres ont LIST/INFO entre les deux.
    if (gotFmt && gotData)
    {
      // On peut sortir ici car fact est normalement avant data pour ADPCM.
      // Si fact était déjà passé, gotFact est déjà renseigné.
      break;
    }
  }

  if (!gotFmt || !gotData) return false;
  if (channels != 1 && channels != 2) return false;
  if (sampleRate < 8000 || sampleRate > 48000) return false;
  if (blockAlign == 0) return false;

  if (audioFormat == CODEC_PCM16)
  {
    if (bits != 16) return false;

    v.codec = CODEC_PCM16;
    v.stereo = channels == 2;
    v.sampleRate = sampleRate;
    v.bytesPerFrame = blockAlign;
    v.wavBlockAlign = blockAlign;
    v.adpcmSamplesPerBlock = 0;
    v.totalFrames = v.dataSize / v.bytesPerFrame;

    return v.totalFrames > 0;
  }

  if (audioFormat == CODEC_IMA_ADPCM)
  {
    if (channels != 1) return false;
    if (bits != 4) return false;
    if (blockAlign < 8) return false;

    if (samplesPerBlock == 0)
    {
      samplesPerBlock = ((blockAlign - 4) * 2) + 1;
    }

    uint32_t decodedBytes = (uint32_t)samplesPerBlock * 2UL;
    if (decodedBytes > STREAM_BLOCK_BYTES) return false;

    v.codec = CODEC_IMA_ADPCM;
    v.stereo = false;
    v.sampleRate = sampleRate;
    v.bytesPerFrame = 2;          // PCM mono décodé
    v.wavBlockAlign = blockAlign; // bloc ADPCM compressé
    v.adpcmSamplesPerBlock = samplesPerBlock;

    uint32_t fullBlocks = v.dataSize / v.wavBlockAlign;
    uint32_t rem = v.dataSize % v.wavBlockAlign;

    uint32_t blockFrames = fullBlocks * (uint32_t)v.adpcmSamplesPerBlock;

    if (rem >= 4)
    {
      blockFrames += ((rem - 4) * 2) + 1;
    }

    if (gotFact && factSamples > 0 && factSamples <= blockFrames)
    {
      v.totalFrames = factSamples;
    }
    else
    {
      v.totalFrames = blockFrames;
    }
#ifdef AUDIO_DEBUG_WAV
    Serial.printf(
      "[WAV ADPCM] rate=%lu block=%u spb=%u data=%lu fact=%lu frames=%lu dur=%.3fs\r\n",
      (unsigned long)v.sampleRate,
      v.wavBlockAlign,
      v.adpcmSamplesPerBlock,
      (unsigned long)v.dataSize,
      (unsigned long)(gotFact ? factSamples : 0),
      (unsigned long)v.totalFrames,
      (float)v.totalFrames / (float)v.sampleRate

    );
#endif
    return v.totalFrames > 0;
  }

  return false;
}

bool EspBoatAudio::decodeImaAdpcmMonoBlock(const uint8_t* in,
                                           uint32_t inBytes,
                                           uint8_t* out,
                                           uint32_t outCapacity,
                                           uint32_t& outBytes,
                                           uint32_t& outFrames) {
  outBytes = 0;
  outFrames = 0;

  if (!in || !out || inBytes < 4 || outCapacity < 2) {
    return false;
  }

  int16_t predictor =
    int16_t(uint16_t(in[0]) | (uint16_t(in[1]) << 8));

  uint8_t index = in[2];
  if (index > 88) index = 88;

  out[0] = uint8_t(uint16_t(predictor) & 0xFF);
  out[1] = uint8_t((uint16_t(predictor) >> 8) & 0xFF);

  outBytes = 2;
  outFrames = 1;

  for (uint32_t i = 4; i < inBytes; i++) {
    uint8_t byte = in[i];

    for (uint8_t n = 0; n < 2; n++) {
      if (outBytes + 2 > outCapacity) {
        return true;
      }

      uint8_t nibble =
        (n == 0) ?
        (byte & 0x0F) :
        ((byte >> 4) & 0x0F);

      predictor = decodeImaNibble(nibble, predictor, index);

      out[outBytes + 0] = uint8_t(uint16_t(predictor) & 0xFF);
      out[outBytes + 1] = uint8_t((uint16_t(predictor) >> 8) & 0xFF);

      outBytes += 2;
      outFrames++;
    }
  }

  return outFrames > 0;
}

bool EspBoatAudio::readFrame(Voice& v,
                             uint32_t frameIndex,
                             int16_t& l,
                             int16_t& r) {
  if (v.totalFrames == 0 || !v.buffer) {
    l = 0;
    r = 0;
    return false;
  }

  if (frameIndex >= v.totalFrames) {
    if (!v.loop) {
      l = 0;
      r = 0;
      return false;
    }

    frameIndex %= v.totalFrames;
  }

  if (v.codec == CODEC_IMA_ADPCM) {
    if (!v.decodedBlock || v.adpcmSamplesPerBlock == 0 || v.wavBlockAlign == 0) {
      l = 0;
      r = 0;
      return false;
    }

    uint32_t blockIndex = frameIndex / v.adpcmSamplesPerBlock;
    uint32_t frameInBlock = frameIndex % v.adpcmSamplesPerBlock;

    const uint32_t capacity = uint32_t(v.adpcmSamplesPerBlock) * v.bytesPerFrame;
    uint8_t slot;
    if (v.decodedBlockIndex == blockIndex) slot = 0;
    else if (v.decodedAltIndex == blockIndex) slot = 1;
    else {
      slot = v.decodedLastSlot ^ 1u;
#if AUDIO_DIAG_ENABLED
      ++diag.decodes;
      const uint32_t decodeStartUs = micros();
#endif
      const uint32_t compressedOffset = blockIndex * uint32_t(v.wavBlockAlign);
      if (compressedOffset >= v.dataSize) { l = r = 0; return false; }
      uint32_t inBytes = v.wavBlockAlign;
      if (inBytes > v.dataSize - compressedOffset) inBytes = v.dataSize - compressedOffset;
      uint32_t outBytes = 0, outFrames = 0;
      // Invalidate before writing: a failed decode must not leave a stale cache hit.
      if (slot == 0) v.decodedBlockIndex = 0xFFFFFFFFUL;
      else v.decodedAltIndex = 0xFFFFFFFFUL;
      if (!decodeImaAdpcmMonoBlock(v.buffer + compressedOffset, inBytes,
          v.decodedBlock + slot * capacity, capacity, outBytes, outFrames)) {
        l = r = 0; return false;
      }
      if (slot == 0) {
        v.decodedBlockIndex = blockIndex; v.decodedBlockBytes = outBytes;
        v.decodedBlockFrames = outFrames;
      } else { v.decodedAltIndex = blockIndex; v.decodedAltFrames = outFrames; }
#if AUDIO_DIAG_ENABLED
      const uint32_t decodeUs = micros() - decodeStartUs;
      if (decodeUs > diag.decodeMax) diag.decodeMax = decodeUs;
#endif
    }
    v.decodedLastSlot = slot;
    if (frameInBlock >= (slot == 0 ? v.decodedBlockFrames : v.decodedAltFrames)) {
      l = r = 0; return false;
    }
    uint8_t* p = v.decodedBlock + slot * capacity + frameInBlock * v.bytesPerFrame;

    l = int16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
    r = l;

    return true;
  }

  uint8_t* p = v.buffer + frameIndex * v.bytesPerFrame;

  l = int16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));

  if (v.stereo) {
    r = int16_t(uint16_t(p[2]) | (uint16_t(p[3]) << 8));
  } else {
    r = l;
  }

  return true;
}

void EspBoatAudio::updateStep(Voice& v) {
  double base = double(v.sampleRate) / double(outRate);
  double step = base * double(v.pitch) * 65536.0;

  if (step < 1.0) step = 1.0;
  if (step > 262144.0) step = 262144.0;

  v.stepQ16 = uint32_t(step);
}

bool EspBoatAudio::tdgAttach(VoiceId idle, VoiceId rev, uint8_t intervals, uint32_t accentMask) {
  if (!renderMutex || idle >= VOICE_COUNT || rev >= VOICE_COUNT || idle == rev) return false;
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  tdg.enabled = false;
  Voice& ref = voices[idle];
  bool ok = ref.active && ref.buffer && !ref.streaming && ref.totalFrames > 0;
  if (ok) {
    tdg.idle = idle; tdg.rev = rev;
    tdg.clock.reset(ref.totalFrames, intervals);
    tdg.accentMask = accentMask;
    tdg.jakeActive = tdg.jakeRequested = false;
    tdg.jakeMix = 0;
    for (uint8_t i = 0; i < VOICE_COUNT; ++i) {
      bool selected = i == idle || i == rev || i == VOICE_TDG_KNOCK ||
                      i == VOICE_TDG_TURBO || i == VOICE_TDG_FAN || i == VOICE_TDG_CHARGER || i == VOICE_TDG_JAKE;
      Voice& v = voices[i];
      tdg.member[i] = selected && v.buffer && !v.streaming && v.totalFrames > 0;
      tdg.generations[i] = v.generation;
      if (tdg.member[i]) {
        v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
        v.fading = v.pitchFading = v.stopAfterFade = false;
        v.queueCount = 0; v.queuePending = false;
        v.loop = i != VOICE_TDG_KNOCK;
        v.active = i != VOICE_TDG_KNOCK;
      }
    }
    tdg.step = ref.stepQ16;
    tdg.enabled = true;
  }
  xSemaphoreGive(renderMutex);
  return ok;
}

void EspBoatAudio::tdgDetach() {
  if (!renderMutex) return;
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  tdg.enabled = false;
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::tdgSet(float pitch, float idleGain, float revGain, float knockGain,
                          float adaptiveGain, float turboGain, float fanGain,
                          bool jake, float jakeGain, float chargerGain) {
  if (!renderMutex) return;
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  if (tdg.enabled) {
    Voice& ref = voices[tdg.idle];
    ref.pitch = constrain(pitch, 0.10f, 4.0f);
    updateStep(ref); tdg.step = ref.stepQ16;
    tdg.idleGain = constrain(idleGain, 0.0f, 3.0f);
    tdg.revGain = constrain(revGain, 0.0f, 3.0f);
    tdg.knockGain = constrain(knockGain, 0.0f, 3.0f);
    tdg.adaptiveGain = constrain(adaptiveGain, 0.0f, 2.0f);
    tdg.jakeRequested = jake; tdg.jakeGain = constrain(jakeGain, 0.0f, 3.0f);
    voices[VOICE_TDG_TURBO].volume = constrain(turboGain, 0.0f, 3.0f);
    voices[VOICE_TDG_FAN].volume = constrain(fanGain, 0.0f, 3.0f);
    voices[VOICE_TDG_CHARGER].volume = constrain(chargerGain,0.0f,3.0f);
    if (trace.enabled) {
      if (ref.pitch<trace.pitchMin) trace.pitchMin=ref.pitch;
      if (ref.pitch>trace.pitchMax) trace.pitchMax=ref.pitch;
      const float g=tdg.idleGain+tdg.revGain;
      if (g<trace.gainMin) trace.gainMin=g;
      if (g>trace.gainMax) trace.gainMax=g;
    }
  }
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::tdgPrepareFrame() {
  if (!tdg.enabled) return;
  Voice& ref = voices[tdg.idle];
  if (!ref.active || !ref.buffer || ref.generation != tdg.generations[tdg.idle]) {
    ++trace.invalidRef;
    tdg.enabled = false; return;
  }
  // Any reused optional voice is removed from the group before touching it.
  for (uint8_t i = 0; i < VOICE_COUNT; ++i) {
    if (tdg.member[i] && (!voices[i].buffer || voices[i].generation != tdg.generations[i]))
      tdg.member[i] = false;
  }
  if (tdg.clock.wrapped) {
    const bool wasJake = tdg.jakeActive;
    tdg.jakeActive = tdg.jakeRequested && tdg.member[VOICE_TDG_JAKE];
    if (tdg.jakeActive && !wasJake) {
      voices[VOICE_TDG_JAKE].posQ16 = 0;
      if (tdg.member[VOICE_TDG_KNOCK]) voices[VOICE_TDG_KNOCK].active = false;
    }
  }
  for (uint8_t i = 0; i < VOICE_COUNT; ++i) {
    if (!tdg.member[i] || i == VOICE_TDG_KNOCK) continue;
    Voice& v = voices[i];
    v.stepQ16 = tdg.step; // common source-sample rate, even for differing WAV rates
    if (i == tdg.idle || i == tdg.rev)
      v.posQ16 = tdg.clock.phase % (uint64_t(v.totalFrames) << 16);
  }
  const float jakeStep = 1.0f / max(1.0f, float(outRate) * 0.005f);
  tdg.jakeMix = tdg.jakeActive ? min(1.0f, tdg.jakeMix + jakeStep) : max(0.0f, tdg.jakeMix - jakeStep);
  ref.volume = (1.0f - tdg.jakeMix) * tdg.idleGain;
  if (tdg.member[tdg.rev]) voices[tdg.rev].volume = (1.0f - tdg.jakeMix) * tdg.revGain;
  if (tdg.member[VOICE_TDG_JAKE]) voices[VOICE_TDG_JAKE].volume = tdg.jakeMix * tdg.jakeGain;
}

bool EspBoatAudio::beierAttach(uint8_t group) {
 if(group>1) return false;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if (!renderMutex) return false;
 xSemaphoreTake(renderMutex, portMAX_DELAY);
 beier = BeierRuntime{};
 beier.idleGeneration=voices[idleId].generation;
 const VoiceId ids[3]={normalId,accelId,decelId};
 Voice& ref=voices[normalId];
 // Each ADPCM voice owns its decode cache; synchronization uses decoded frames,
 // so compressed block layouts need not be identical between variants.
 const auto ready=[](const Voice& v) {
  const bool codecReady=v.codec==CODEC_PCM16 ||
   (v.codec==CODEC_IMA_ADPCM && !v.stereo && v.decodedBlock &&
    v.wavBlockAlign>=4 && v.adpcmSamplesPerBlock>0);
  return v.active && v.buffer && !v.streaming && v.totalFrames>0 && codecReady;
 };
 bool ok=ready(ref);
 if(ok) {
  for(uint8_t i=0;i<3;++i) {
   Voice& v=voices[ids[i]];
   bool match=ready(v)&&v.stereo==ref.stereo&&v.totalFrames==ref.totalFrames&&v.sampleRate==ref.sampleRate&&v.bytesPerFrame==ref.bytesPerFrame;
   beier.present[i]=match;beier.generations[i]=v.generation;
   if(match) {v.posQ16=ref.posQ16;v.loop=true;v.fading=false;v.pitchFading=false;v.stopAfterFade=false;v.volume=0;}
   else if(i) {v.active=false;v.volume=0;}
  }
  beier.enabled=true;
 }
 xSemaphoreGive(renderMutex);return ok;
}
bool EspBoatAudio::beierVariantAvailable(uint8_t index, uint8_t group) {
 if(group>1) return false;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if(index>2||!renderMutex)return false;
 xSemaphoreTake(renderMutex,portMAX_DELAY);bool available=beier.enabled&&beier.present[index];xSemaphoreGive(renderMutex);return available;
}
void EspBoatAudio::beierDetach(uint8_t group) {
 if(group>1) return;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if(!renderMutex)return;
 xSemaphoreTake(renderMutex,portMAX_DELAY);beier.enabled=false;xSemaphoreGive(renderMutex);
}
void EspBoatAudio::beierSet(float pitch,float normalGain,float accelGain,float decelGain,uint32_t fadeMs, uint8_t group) {
 if(group>1) return;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if(!renderMutex)return;
 xSemaphoreTake(renderMutex,portMAX_DELAY);
 if(beier.enabled) {
  beier.layers=false;
  Voice& ref=voices[normalId];ref.pitch=constrain(pitch,0.1f,4.0f);updateStep(ref);
  const float target[3]={normalGain,accelGain,decelGain};bool changed=false;
  for(uint8_t i=0;i<3;++i) {const float g=beier.present[i]?constrain(target[i],0.0f,2.0f):0.0f;if(fabsf(g-beier.targets[i])>0.0001f)changed=true;}
  if(changed) {
   for(uint8_t i=0;i<3;++i){beier.starts[i]=beier.gains[i];beier.targets[i]=beier.present[i]?constrain(target[i],0.0f,2.0f):0.0f;}
   beier.rampFrames=uint32_t(uint64_t(fadeMs)*outRate/1000);beier.rampIndex=0;
  }
 }
 xSemaphoreGive(renderMutex);
}
void EspBoatAudio::beierSetLayers(float pitch,float idleGain,float runMix,float normalGain,float accelGain,float decelGain,uint32_t fadeMs, uint8_t group) {
 if(group>1) return;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if(!renderMutex)return;
 xSemaphoreTake(renderMutex,portMAX_DELAY);
 if(beier.enabled) {
  beier.layers=true;
  beier.idleGain=constrain(idleGain,0.0f,2.0f);
  beier.runMix=constrain(runMix,0.0f,1.0f);
  Voice& idle=voices[idleId];
  if(idle.active&&idle.generation==beier.idleGeneration&&!idle.fading)
    idle.baseVolume=idle.volume=beier.idleGain;
  Voice& ref=voices[normalId];ref.pitch=constrain(pitch,0.1f,4.0f);updateStep(ref);
  const float target[3]={normalGain,accelGain,decelGain};bool changed=false;
  for(uint8_t i=0;i<3;++i) {const float g=beier.present[i]?constrain(target[i],0.0f,2.0f):0.0f;if(fabsf(g-beier.targets[i])>0.0001f)changed=true;}
  if(changed) {
   for(uint8_t i=0;i<3;++i){beier.starts[i]=beier.gains[i];beier.targets[i]=beier.present[i]?constrain(target[i],0.0f,2.0f):0.0f;}
   beier.rampFrames=uint32_t(uint64_t(fadeMs)*outRate/1000);beier.rampIndex=0;
  }
 }
 xSemaphoreGive(renderMutex);
}
void EspBoatAudio::beierPrepareFrame(uint8_t group) {
 if(group>1) return;
 auto& beier=group?beierSecond:this->beier;
 const VoiceId idleId=group?VOICE_ENGINE2_A:VOICE_ENGINE_A;
 const VoiceId normalId=group?VOICE_ENGINE2_B:VOICE_ENGINE_B;
 const VoiceId accelId=group?VOICE_BEIER2_ACCEL:VOICE_BEIER_ACCEL;
 const VoiceId decelId=group?VOICE_BEIER2_DECEL:VOICE_BEIER_DECEL;
 if(!beier.enabled)return;
 const VoiceId ids[3]={normalId,accelId,decelId};
 Voice& ref=voices[normalId];
 if(!ref.active||!ref.buffer||ref.generation!=beier.generations[0]){beier.enabled=false;return;}
 if(beier.rampIndex<beier.rampFrames)++beier.rampIndex;
 const float t=beier.rampFrames?float(beier.rampIndex)/beier.rampFrames:1.0f;
 for(uint8_t i=0;i<3;++i) {
  if(!beier.present[i])continue;Voice& v=voices[ids[i]];
  if(!v.active||!v.buffer||v.generation!=beier.generations[i]){beier.present[i]=false;continue;}
  beier.gains[i]=beier.starts[i]+(beier.targets[i]-beier.starts[i])*t;
  v.posQ16=ref.posQ16;v.stepQ16=ref.stepQ16;v.pitch=ref.pitch;v.volume=beier.gains[i]*(beier.layers?beier.runMix:1.0f);
 }
}


void EspBoatAudio::render(uint32_t* out, uint32_t frames) {
  if (!renderMutex) {
    memset(out, 0, frames * sizeof(uint32_t));
    return;
  }

  const uint32_t lockBeginUs = micros();
  xSemaphoreTake(renderMutex, portMAX_DELAY);
  const uint32_t waitUs = micros() - lockBeginUs;
  if (waitUs > trace.waitMaxUs) trace.waitMaxUs = waitUs;
  if (waitUs > uint32_t(uint64_t(frames) * 1000000 / outRate)) ++trace.waitLate;

#if AUDIO_DIAG_ENABLED
  if (waitUs>diag.lockMax) diag.lockMax=waitUs;
  diag.active=0; diag.streaming=0;
  for (uint8_t n=0;n<VOICE_COUNT;++n) if (voices[n].active) {
    ++diag.active; if (voices[n].streaming) ++diag.streaming;
  }
  diag.master=masterVolume;
#endif
  float mv = masterVolume;
#if AUDIO_DIAG_ENABLED
  uint32_t renderedPeak=0,sourcePeak=0;
#endif

  for (uint32_t i = 0; i < frames; i++) {
    tdgPrepareFrame();
    beierPrepareFrame(0);
    beierPrepareFrame(1);
    int32_t mixL = 0;
    int32_t mixR = 0;

    for (uint8_t vi = 0; vi < VOICE_COUNT; vi++) {
      Voice& v = voices[vi];

      if (!v.active) continue;

      if (v.fading) {
        uint32_t now = millis();
        uint32_t elapsed = now - v.fadeStartMs;

        if (elapsed >= v.fadeDurationMs) {
          v.volume = v.fadeTargetVolume;
          v.fading = false;

          if (v.stopAfterFade) {
            v.active = false;
            v.stopAfterFade = false;
            continue;
          }
        } else {
          float t = float(elapsed) / float(v.fadeDurationMs);
          v.volume = v.fadeStartVolume + ((v.fadeTargetVolume - v.fadeStartVolume) * t);
        }
      }

      if (v.pitchFading) {
        uint32_t now = millis();
        uint32_t elapsed = now - v.pitchFadeStartMs;

        if (elapsed >= v.pitchFadeDurationMs) {
          v.pitch = v.pitchFadeTarget;
          v.pitchFading = false;
        } else {
          float t = float(elapsed) / float(v.pitchFadeDurationMs);
          v.pitch = v.pitchFadeStart + ((v.pitchFadeTarget - v.pitchFadeStart) * t);
        }

        updateStep(v);
      }

      if (v.streaming) {
        uint8_t pb = v.streamPlayBlock;

        if (!v.streamBlockReady[pb] ||
            !v.streamBlock[pb] ||
            v.streamPlayOffset + v.bytesPerFrame > v.streamBlockBytes[pb]) {

          if (v.streamBlockReady[pb]) {
            v.streamBlockReady[pb] = 0;
            v.streamBlockBytes[pb] = 0;
          }

          uint8_t other = pb ^ 1;

          if (v.streamBlockReady[other]) {
            v.streamPlayBlock = other;
            v.streamPlayOffset = 0;
            pb = other;
          } else {
#if AUDIO_DIAG_ENABLED
            if (!v.streamEOF) ++diag.streamMiss;
#endif
            if (v.streamEOF) {
              v.active = false;

              if (v.queueIndex < v.queueCount) {
                v.queuePending = true;
              }
            }

            continue;
          }
        }

        uint8_t* p = v.streamBlock[pb] + v.streamPlayOffset;

        int16_t sl =
          int16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));

        int16_t sr = sl;

        if (v.stereo) {
          sr = int16_t(uint16_t(p[2]) | (uint16_t(p[3]) << 8));
        }

        mixL += int32_t(float(sl) * v.volume);
        mixR += int32_t(float(sr) * v.volume);

        uint32_t oldFrame = uint32_t(v.posQ16 >> 16);

        v.posQ16 += v.stepQ16;

        uint32_t newFrame = uint32_t(v.posQ16 >> 16);
        uint32_t framesToAdvance = newFrame - oldFrame;

        while (framesToAdvance > 0 && v.active) {
          framesToAdvance--;

          v.streamPlayOffset += v.bytesPerFrame;

          if (v.streamPlayOffset >= v.streamBlockBytes[pb]) {
            v.streamBlockReady[pb] = 0;
            v.streamBlockBytes[pb] = 0;
            v.streamPlayOffset = 0;

            uint8_t other = pb ^ 1;

            if (v.streamBlockReady[other]) {
              v.streamPlayBlock = other;
              pb = other;
            } else {
              if (v.streamEOF) {
                v.active = false;

                if (v.queueIndex < v.queueCount) {
                  v.queuePending = true;
                }
              }

              break;
            }
          }
        }

        continue;
      }

      if (!v.buffer) continue;

      uint32_t frame = uint32_t(v.posQ16 >> 16);

      if (frame >= v.totalFrames) {
        if (v.loop) {

          if (v.stopRequested) {
            v.stopRequested = false;
            v.loop = false;
            v.active = false;

            if (v.queueIndex < v.queueCount) {
              v.queuePending = true;
            }

            continue;
          }

          uint64_t totalQ16 = ((uint64_t)v.totalFrames) << 16;

          if (totalQ16 > 0) {
            v.posQ16 %= totalQ16;
          }

          frame = uint32_t(v.posQ16 >> 16);
        } else if (v.repeatLeft > 0) {
          v.repeatLeft--;
          v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
          frame = 0;
        } else {
          v.active = false;

          if (v.queueIndex < v.queueCount) {
            v.queuePending = true;
          }

          continue;
        }
      }

      uint32_t nextFrame = frame + 1;

      if (nextFrame >= v.totalFrames) {
        nextFrame = (v.loop || v.repeatLeft > 0) ? 0 : frame;
      }

      int16_t l0 = 0;
      int16_t r0 = 0;
      int16_t l1 = 0;
      int16_t r1 = 0;

      if (!readFrame(v, frame, l0, r0)) {
#if AUDIO_DIAG_ENABLED
        ++diag.readFails;
#endif
        continue;
      }

      const uint32_t frac = uint32_t(v.posQ16 & 0xFFFF);
      if (frac == 0 || !readFrame(v, nextFrame, l1, r1)) {
        l1 = l0;
        r1 = r0;
      }


      int32_t l =
        int32_t(l0) +
        (((int64_t(l1) - int64_t(l0)) * int64_t(frac)) >> 16);

      int32_t r =
        int32_t(r0) +
        (((int64_t(r1) - int64_t(r0)) * int64_t(frac)) >> 16);

      mixL += int32_t(float(l) * v.volume);
      mixR += int32_t(float(r) * v.volume);

      v.posQ16 += v.stepQ16;
    }

    if (tdg.enabled) {
      const uint32_t events = tdg.clock.advance(tdg.step);
      if (tdg.member[VOICE_TDG_KNOCK] && events && !tdg.jakeActive) {
        Voice& k = voices[VOICE_TDG_KNOCK];
        // The last crossed event wins, matching a monophonic restart.
        uint8_t n = 0;
        for (uint8_t b = 0; b < tdg.clock.intervals; ++b)
          if (events & (uint32_t(1) << b)) n = b;
        k.posQ16 = 0; k.active = true;
        k.volume = tdg.knockGain * ((tdg.accentMask & (uint32_t(1) << n)) ? 1.0f : tdg.adaptiveGain);
        k.pitch = 1.0f; updateStep(k); // fixed timbre, independent of engine pitch
      }
    }
#if AUDIO_DIAG_ENABLED
    uint32_t rawL=mixL<0?uint32_t(-int64_t(mixL)):uint32_t(mixL);
    uint32_t rawR=mixR<0?uint32_t(-int64_t(mixR)):uint32_t(mixR);
    if(rawL>sourcePeak)sourcePeak=rawL;
    if(rawR>sourcePeak)sourcePeak=rawR;
#endif
    mixL = int32_t(float(mixL) * mv);
    mixR = int32_t(float(mixR) * mv);

    mixL = softLimit(mixL);
    mixR = softLimit(mixR);

    int16_t l16 = clip16(mixL);
    int16_t r16 = clip16(mixR);

#if AUDIO_DIAG_ENABLED
    uint32_t peakL=l16<0?uint32_t(-int32_t(l16)):uint32_t(l16);
    uint32_t peakR=r16<0?uint32_t(-int32_t(r16)):uint32_t(r16);
    if(peakL>renderedPeak)renderedPeak=peakL;
    if(peakR>renderedPeak)renderedPeak=peakR;
#endif
    out[i] =
      ((uint32_t)(uint16_t)l16 << 16) |
      ((uint16_t)r16);
  }

#if AUDIO_DIAG_ENABLED
  diag.peak = renderedPeak;
  const bool silent=renderedPeak==0 && diag.active!=0;
  if(silent && !silentRun) {
    if(silentCount<4) {
      SilentEvent& event=silentEvents[silentWrite];
      event=SilentEvent{}; event.ms=millis(); event.master=mv; event.sourcePeak=sourcePeak;
      for(uint8_t n=0;n<VOICE_COUNT && event.count<6;++n) if(voices[n].active) {
        SilentVoice& entry=event.voice[event.count++]; const Voice& v=voices[n];
        entry.id=n;entry.generation=v.generation;entry.frame=uint32_t(v.posQ16>>16);
        entry.length=v.totalFrames;entry.gain=v.volume;entry.pitch=v.pitch;entry.streaming=v.streaming;
        strncpy(entry.file,v.currentPath,sizeof(entry.file)-1);
      }
      silentWrite=(silentWrite+1)%4;++silentCount;
    } else ++silentDropped;
  }
  silentRun=silent;
#endif
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::freeVoiceBuffer(Voice& v) {
  if (trace.enabled && v.buffer) { ++trace.releases; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  if (v.buffer && v.ownsBuffer) {
    heap_caps_free(v.buffer);
  }

  v.buffer = nullptr;
  v.ownsBuffer = true;

  if (v.decodedBlock) {
    heap_caps_free(v.decodedBlock);
    v.decodedBlock = nullptr;
  }

  v.decodedBlockIndex = 0xFFFFFFFFUL;
  v.decodedBlockBytes = 0;
  v.decodedBlockFrames = 0;
  v.decodedAltIndex = 0xFFFFFFFFUL;
  v.decodedAltFrames = 0;
  v.decodedLastSlot = 1;

  for (uint8_t i = 0; i < STREAM_BLOCK_COUNT; i++) {
    if (v.streamBlock[i]) {
      heap_caps_free(v.streamBlock[i]);
      v.streamBlock[i] = nullptr;
    }

    if (v.streamCompressedBlock[i]) {
      heap_caps_free(v.streamCompressedBlock[i]);
      v.streamCompressedBlock[i] = nullptr;
    }

    v.streamBlockBytes[i] = 0;
    v.streamBlockReady[i] = 0;
    v.streamCompressedBlockBytes[i] = 0;
  }
}

void EspBoatAudio::resetVoiceRuntime(Voice& v) {
  v.active = false;
  v.loop = false;
  v.repeatLeft = 0;
  v.stereo = false;
  v.streaming = false;
  v.codec = CODEC_PCM16;
  v.streamStop = false;
  v.streamEOF = false;
  v.stopRequested = false;
  v.priority = 0;
  v.volume = 1.0f;
  v.baseVolume = 1.0f;
  v.pitch = 1.0f;

  v.fadeStartVolume = 1.0f;
  v.fadeTargetVolume = 1.0f;
  v.fadeStartMs = 0;
  v.fadeDurationMs = 0;
  v.fading = false;
  v.stopAfterFade = false;

  v.pitchFadeStart = 1.0f;
  v.pitchFadeTarget = 1.0f;
  v.pitchFadeStartMs = 0;
  v.pitchFadeDurationMs = 0;
  v.pitchFading = false;

  v.sampleRate = 44100;
  v.dataStart = 0;
  v.dataSize = 0;
  v.totalFrames = 0;
  v.bytesPerFrame = 2;
  v.wavBlockAlign = 2;
  v.adpcmSamplesPerBlock = 0;
  v.posQ16 = 0;
  if (trace.enabled) { ++trace.resets; trace.lastMemoryMs=millis(); trace.lastMemoryId=255; for (uint32_t n=0;n<VOICE_COUNT;++n) if (&v==&voices[n]) trace.lastMemoryId=n; }
  v.stepQ16 = 65536;
  v.buffer = nullptr;
  v.ownsBuffer = true;
  v.decodedBlock = nullptr;
  v.decodedBlockIndex = 0xFFFFFFFFUL;
  v.decodedBlockBytes = 0;
  v.decodedBlockFrames = 0;
  v.decodedAltIndex = 0xFFFFFFFFUL;
  v.decodedAltFrames = 0;
  v.decodedLastSlot = 1;

  for (uint8_t i = 0; i < STREAM_BLOCK_COUNT; i++) {
    v.streamBlock[i] = nullptr;
    v.streamBlockBytes[i] = 0;
    v.streamBlockReady[i] = 0;
    v.streamCompressedBlock[i] = nullptr;
    v.streamCompressedBlockBytes[i] = 0;
  }

  v.streamPlayBlock = 0;
  v.streamPlayOffset = 0;
  v.streamPath[0] = 0;
  v.currentPath[0] = 0;

  v.queueCount = 0;
  v.queueIndex = 0;
  v.queuePending = false;

  for (uint8_t i = 0; i < VOICE_QUEUE_MAX; i++) {
    v.queue[i].path[0] = 0;
    v.queue[i].loop = false;
    v.queue[i].repeatCount = 1;
    v.queue[i].volume = 1.0f;
    v.queue[i].pitch = 1.0f;
    v.queue[i].priority = 1;
  }
}

int16_t EspBoatAudio::clip16(int32_t x) {
  if (x > 32767) return 32767;
  if (x < -32768) return -32768;
  return int16_t(x);
}

int32_t EspBoatAudio::softLimit(int32_t x) {
  const int32_t limit = 28000;

  if (x > limit) {
    return limit + ((x - limit) / 4);
  }

  if (x < -limit) {
    return -limit + ((x + limit) / 4);
  }

  return x;
}



EspBoatAudio::AudioHandle EspBoatAudio::engineCrossfade(const char* newPath,
                                                        uint32_t durationMs,
                                                        float volume,
                                                        float pitch,
                                                        uint8_t priority,
                                                        bool stream)
{
  if (!newPath)
    return AudioHandle{};

  VoiceId oldVoice = activeEngineVoice;
  VoiceId newVoice = inactiveEngineVoice;

  AudioHandle h;

  if (stream) {
    h = playVoiceStream(newVoice, newPath, true, 0.0f, pitch, priority);
  } else {
    h = playVoice(newVoice, newPath, true, 0.0f, pitch, priority);
  }

  if (!h.valid())
    return AudioHandle{};

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[newVoice].active) {
    voices[newVoice].baseVolume = constrain(volume, 0.0f, 2.0f);
    voices[newVoice].volume = 0.0f;
    startFadeNoLock(voices[newVoice], voices[newVoice].baseVolume, durationMs, false);
  }

  if (voices[oldVoice].active) {
    startFadeNoLock(voices[oldVoice], 0.0f, durationMs, true);
  }

  activeEngineVoice = newVoice;
  inactiveEngineVoice = oldVoice;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}

EspBoatAudio::AudioHandle EspBoatAudio::ambientCrossfade(const char* newPath,
                                                         uint32_t durationMs,
                                                         float volume,
                                                         float pitch,
                                                         uint8_t priority,
                                                         bool stream)
{
  if (!newPath)
    return AudioHandle{};

  VoiceId oldVoice = activeAmbientVoice;
  VoiceId newVoice = inactiveAmbientVoice;

  AudioHandle h;

  if (stream) {
    h = playVoiceStream(newVoice, newPath, true, 0.0f, pitch, priority);
  } else {
    h = playVoice(newVoice, newPath, true, 0.0f, pitch, priority);
  }

  if (!h.valid())
    return AudioHandle{};

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  if (voices[newVoice].active) {
    voices[newVoice].baseVolume = constrain(volume, 0.0f, 2.0f);
    voices[newVoice].volume = 0.0f;
    startFadeNoLock(voices[newVoice], voices[newVoice].baseVolume, durationMs, false);
  }

  if (voices[oldVoice].active) {
    startFadeNoLock(voices[oldVoice], 0.0f, durationMs, true);
  }

  activeAmbientVoice = newVoice;
  inactiveAmbientVoice = oldVoice;

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);

  return h;
}

EspBoatAudio::VoiceId EspBoatAudio::currentEngineVoice() const {
  return activeEngineVoice;
}

EspBoatAudio::VoiceId EspBoatAudio::currentAmbientVoice() const {
  return activeAmbientVoice;
}

void EspBoatAudio::fadeHandle(AudioHandle h, float targetVolume, uint32_t durationMs)
{
  if (!h.valid() || h.voice >= VOICE_COUNT || !mutex || !renderMutex)
    return;

  targetVolume = constrain(targetVolume, 0.0f, 2.0f);

  xSemaphoreTake(renderMutex, portMAX_DELAY);
  xSemaphoreTake(mutex, portMAX_DELAY);

  Voice& v = voices[h.voice];

  if (v.active && v.generation == h.generation)
  {
    v.baseVolume = targetVolume;
    startFadeNoLock(v, targetVolume, durationMs, false);
  }

  xSemaphoreGive(mutex);
  xSemaphoreGive(renderMutex);
}

void EspBoatAudio::printFxCacheStatus()
{
  Serial.println(F("─────── FX CACHE ───────"));

  uint32_t total = 0;
  uint8_t used = 0;
  uint8_t pinnedCount = 0;

  for (uint8_t i = 0; i < FX_CACHE_COUNT; i++)
  {
    if (!fxCache[i].valid)
      continue;

    used++;
    total += fxCache[i].dataSize;

    if (fxCache[i].pinned)
      pinnedCount++;

    Serial.printf(
      "%02u : %7lu bytes | %s | %s | use=%lu | %s\r\n",
      i,
      (unsigned long)fxCache[i].dataSize,
      fxCache[i].codec == CODEC_IMA_ADPCM ? "ADPCM" : "PCM16",
      fxCache[i].pinned ? "PIN" : "RAM",
      (unsigned long)fxCache[i].useCount,
      fxCache[i].path
    );
  }

  Serial.printf("Profil PSRAM   : %s\r\n",
                psramProfile == PSRAM_PROFILE_8MB ? "8MB" : "2MB");

  Serial.printf("Slots utilisés : %u / %u\r\n", used, FX_CACHE_COUNT);
  Serial.printf("Slots pinned   : %u\r\n", pinnedCount);
  Serial.printf("Total cache    : %lu KB\r\n", (unsigned long)(total / 1024));
  Serial.printf("PSRAM totale   : %lu KB\r\n", (unsigned long)(ESP.getPsramSize() / 1024));
  Serial.printf("PSRAM libre    : %lu KB\r\n", (unsigned long)(ESP.getFreePsram() / 1024));
  Serial.printf("PSRAM utilisée : %lu KB\r\n",
                (unsigned long)((ESP.getPsramSize() - ESP.getFreePsram()) / 1024));

  Serial.println(F("────────────────────────"));
}

uint8_t EspBoatAudio::preloadFolderAdpcmOnly(const char* folder)
{
  return preloadFolderPrefixAdpcmOnly(folder, nullptr);
}

uint8_t EspBoatAudio::preloadFolderPrefixAdpcmOnly(const char* folder, const char* prefix)
{
  if (!folder || !folder[0] || !sdMutex)
    return 0;

  uint8_t loaded = 0;

  xSemaphoreTake(sdMutex, portMAX_DELAY);

  SdFile dir;
  if (!openSdRead(dir, folder))
  {
    xSemaphoreGive(sdMutex);
    Serial.print(F("[FX CACHE] dossier absent : "));
    Serial.println(folder);
    return 0;
  }

  SdFile entry;

  while (entry.openNext(&dir, O_RDONLY))
  {
    if (entry.isDir())
    {
      entry.close();
      continue;
    }

    char name[96];
    entry.getName(name, sizeof(name));
    entry.close();

    if (!name[0])
      continue;

    if (prefix && prefix[0])
    {
      if (strncmp(name, prefix, strlen(prefix)) != 0)
        continue;
    }

    if (strstr(name, "Copie") || strstr(name, "copie"))
      continue;

    if (strncmp(name, "222", 3) == 0)
      continue;

    const char* ext = strrchr(name, '.');
    if (!ext)
      continue;

    if (strcasecmp(ext, ".wav") != 0)
      continue;

    char path[160];
    snprintf(path, sizeof(path), "%s/%s", folder, name);

    SdFile test;
    Voice info;
    resetVoiceRuntime(info);

    bool ok = openSdRead(test, path);
    bool parsed = ok ? parseWav(test, info) : false;

    if (ok)
      test.close();

    if (!ok || !parsed)
      continue;

    if (info.codec != CODEC_IMA_ADPCM)
    {
      Serial.print(F("[FX CACHE] skip non ADPCM : "));
      Serial.println(path);
      continue;
    }

    xSemaphoreGive(sdMutex);

//    Serial.print(F("[FX CACHE] preload ADPCM "));
//    Serial.print(path);

    bool loadedOk = preloadFxCache(path, false);
#if AUDIO_DIAG_ENABLED
    Serial.printf("[CACHE-PRELOAD] file=%s result=%s bytes=%lu\n", path,
      loadedOk ? "READY" : "FAIL", (unsigned long)info.dataSize);
#endif

  //  Serial.println(loadedOk ? F(" -> OK") : F(" -> FAIL"));

    if (loadedOk)
      loaded++;

    xSemaphoreTake(sdMutex, portMAX_DELAY);
  }

  dir.close();

  xSemaphoreGive(sdMutex);
#if AUDIO_DIAG_ENABLED
  Serial.printf("[CACHE-PRELOAD] folder=%s loaded=%u\n", folder, unsigned(loaded));
#endif
  return loaded;
}

void EspBoatAudio::clearEngineFxCache()
{
  for (uint8_t i = 0; i < ENGINE_FX_CACHE_COUNT; i++)
  {
    if (engineFxCache[i].valid && engineFxCache[i].buffer)
      heap_caps_free(engineFxCache[i].buffer);

    engineFxCache[i].path[0] = 0;
    engineFxCache[i].buffer = nullptr;
    engineFxCache[i].dataSize = 0;
    engineFxCache[i].totalFrames = 0;
    engineFxCache[i].bytesPerFrame = 0;
    engineFxCache[i].wavBlockAlign = 0;
    engineFxCache[i].adpcmSamplesPerBlock = 0;
    engineFxCache[i].sampleRate = 0;
    engineFxCache[i].stereo = false;
    engineFxCache[i].codec = CODEC_PCM16;
    engineFxCache[i].valid = false;
    engineFxCache[i].pinned = false;
    engineFxCache[i].lastUseMs = 0;
    engineFxCache[i].useCount = 0;
  }
}
void EspBoatAudio::printEngineFxCacheStatus()
{
  Serial.println(F("─────── ENGINE FX CACHE ───────"));

  uint32_t total = 0;
  uint8_t used = 0;

  for (uint8_t i = 0; i < ENGINE_FX_CACHE_COUNT; i++)
  {
    if (!engineFxCache[i].valid)
      continue;

    used++;
    total += engineFxCache[i].dataSize;

    Serial.printf(
      "%02u : %7lu bytes | %s | %s | use=%lu | %s\r\n",
      i,
      (unsigned long)engineFxCache[i].dataSize,
      engineFxCache[i].codec == CODEC_IMA_ADPCM ? "ADPCM" : "PCM16",
      engineFxCache[i].pinned ? "PIN" : "RAM",
      (unsigned long)engineFxCache[i].useCount,
      engineFxCache[i].path
    );
  }

  Serial.printf("Slots moteur   : %u / %u\r\n", used, ENGINE_FX_CACHE_COUNT);
  Serial.printf("Total moteur   : %lu KB\r\n", (unsigned long)(total / 1024));
  Serial.println(F("────────────────────────────────"));
}
void EspBoatAudio::diagnosticTick() {
#if AUDIO_DIAG_ENABLED
  static uint32_t report=0;
  uint32_t now=millis();
  if (now-report<2000) return;
  report=now;
  // Copy under renderMutex; all printing happens after release.
  for(uint8_t n=0;n<4;++n) {
    SilentEvent event;
    if(!renderMutex)break;
    xSemaphoreTake(renderMutex,portMAX_DELAY);
    const bool available=silentCount!=0;
    if(available) {event=silentEvents[silentRead];silentRead=(silentRead+1)%4;--silentCount;}
    xSemaphoreGive(renderMutex);
    if(!available)break;
    Serial.printf("[AUDIO-SILENCE] ms=%lu master=%.4f sourcePeak=%lu voicesAtEnd=%u\n",
      (unsigned long)event.ms,event.master,(unsigned long)event.sourcePeak,unsigned(event.count));
    for(uint8_t v=0;v<event.count;++v) {
      const SilentVoice& entry=event.voice[v];
      Serial.printf("[SILENCE-VOICE] ms=%lu id=%u gen=%lu frameEnd=%lu/%lu gain=%.4f pitch=%.4f stream=%u file=%s\n",
        (unsigned long)event.ms,unsigned(entry.id),(unsigned long)entry.generation,
        (unsigned long)entry.frame,(unsigned long)entry.length,entry.gain,entry.pitch,unsigned(entry.streaming),entry.file);
    }
  }
  // Single producer counters: no Serial or diagnostic mutex in the audio task.
  Serial.printf("[AUDIO-DIAG] ms=%lu blocks=%lu renderMaxUs=%lu lockMaxUs=%lu cycleMaxUs=%lu writeMaxUs=%lu gap2=%lu lastGapMs=%lu ioErr=%lu zeroBlocks=%lu readFail=%lu decodes=%lu decodeMaxUs=%lu streamMissFrames=%lu lastZeroMs=%lu active=%lu stream=%lu peak=%lu master=%.4f stackMin=%lu heap=%lu psram=%lu\n",
    (unsigned long)now,(unsigned long)diag.blocks,(unsigned long)diag.renderMax,
    (unsigned long)diag.lockMax,(unsigned long)diag.cycleMax,(unsigned long)diag.writeMax,
    (unsigned long)diag.slow,(unsigned long)diag.lastSlowMs,(unsigned long)diag.errors,
    (unsigned long)diag.zeroBlocks,(unsigned long)diag.readFails,(unsigned long)diag.decodes,
    (unsigned long)diag.decodeMax,(unsigned long)diag.streamMiss,(unsigned long)diag.lastZeroMs,
    (unsigned long)diag.active,(unsigned long)diag.streaming,(unsigned long)diag.peak,
    diag.master,(unsigned long)diag.stackFree,(unsigned long)ESP.getFreeHeap(),
    (unsigned long)ESP.getFreePsram());
#endif
}

// Caller owns sdMutex. Never remount a card while streaming handles are alive.
bool EspBoatAudio::openSdRead(SdFile& file, const char* path) {
  const uint32_t started = millis();
  if (file.open(path, O_RDONLY)) return true;
  const uint8_t code = storage ? storage->sdErrorCode() : 0;
  const uint8_t data = storage ? storage->sdErrorData() : 0;
  bool recovered = false;
  if (storage) {
    storage->chvol(); // Restore the sketch's volume as SdFile's implicit volume.
    recovered = file.open(path, O_RDONLY);
  }
#if AUDIO_DIAG_ENABLED
  static uint32_t failures = 0, lastReport = 0;
  ++failures;
  const uint32_t now = millis();
  if (failures == 1 || uint32_t(now - lastReport) >= 2000) {
    SdFile root;
    const bool rootOk = root.open("/", O_RDONLY);
    if (rootOk) root.close();
    const uint8_t afterCode = storage ? storage->sdErrorCode() : 0;
    const uint8_t afterData = storage ? storage->sdErrorData() : 0;
    lastReport = now;
    Serial.printf("[SD-OPEN-DIAG] ms=%lu failures=%lu file=%s recovered=%u root=%u cardBefore=0x%02x/0x%02x cardAfter=0x%02x/0x%02x elapsedMs=%lu callerStackMin=%lu bound=%u\n",
      (unsigned long)now, (unsigned long)failures, path, unsigned(recovered), unsigned(rootOk),
      unsigned(code),unsigned(data),unsigned(afterCode),unsigned(afterData),
      (unsigned long)(millis()-started),(unsigned long)uxTaskGetStackHighWaterMark(nullptr),unsigned(storage!=nullptr));
  }
#endif
  return recovered;
}

void EspBoatAudio::tdgSetCharger(float gain){if(!renderMutex)return;xSemaphoreTake(renderMutex,portMAX_DELAY);if(tdg.enabled)voices[VOICE_TDG_CHARGER].volume=constrain(gain,0.0f,3.0f);xSemaphoreGive(renderMutex);}

uint8_t EspBoatAudio::playingFileMask(const char paths[8][96]) {
  if(!mutex || !paths)return 0;
  uint8_t mask=0;
  xSemaphoreTake(mutex,portMAX_DELAY);
  for(uint8_t i=0;i<8;++i) {
    if(!paths[i][0])continue;
    for(uint8_t v=0;v<VOICE_COUNT;++v) {
      if(voices[v].active && !strcasecmp(voices[v].currentPath,paths[i])) {
        mask |= uint8_t(1u<<i);break;
      }
    }
  }
  xSemaphoreGive(mutex);
  return mask;
}

uint32_t EspBoatAudio::playingHandlesMask(const AudioHandle* handles,uint8_t count) {
  if(!mutex || !handles)return 0;
  if(count>32)count=32;
  uint32_t mask=0;xSemaphoreTake(mutex,portMAX_DELAY);
  for(uint8_t i=0;i<count;++i) {
    const auto& h=handles[i];
    if(h.voice<0 || h.voice>=VOICE_COUNT)continue;
    const auto& v=voices[h.voice];
    if(v.active && v.generation==h.generation)mask |= uint32_t(1)<<i;
  }
  xSemaphoreGive(mutex);return mask;
}

bool EspBoatAudio::playingFileWindow(const char* path,uint32_t afterMs,uint32_t beforeEndMs) {
 if(!path || !path[0] || !mutex || !renderMutex)return false;
 bool on=false;
 xSemaphoreTake(renderMutex,portMAX_DELAY);xSemaphoreTake(mutex,portMAX_DELAY);
 for(uint8_t i=0;i<VOICE_COUNT;++i) {
  const auto& v=voices[i];
  if(!v.active || !v.sampleRate || strcasecmp(v.currentPath,path))continue;
  const uint64_t pos=((v.posQ16>>16)*uint64_t(1000))/v.sampleRate;
  const uint64_t len=(uint64_t(v.totalFrames)*1000)/v.sampleRate;
  if(pos>afterMs && len>beforeEndMs && pos<len-beforeEndMs){on=true;break;}
 }
 xSemaphoreGive(mutex);xSemaphoreGive(renderMutex);return on;
}
