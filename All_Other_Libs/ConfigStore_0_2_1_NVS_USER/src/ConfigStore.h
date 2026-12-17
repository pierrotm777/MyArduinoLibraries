#pragma once
#include <Arduino.h>
#include <Preferences.h>

class ConfigStore {
public:
  enum class Result : uint8_t { OK, PARTIAL, EMPTY, CORRUPT, VERSION_MISMATCH, STORAGE_ERROR, NOT_BEGUN };
  struct BlockInfo { const char* name; uint16_t version; void* data; uint32_t size; };

  explicit ConfigStore(const char* nameSpace="cfg", const char* partitionLabel="nvs");
  bool add(const char* name, uint16_t version, void* data, size_t size);
  bool begin();
  void end();
  Result load();
  bool save();
  bool erase();
  void printStatus(Stream& out) const;
  uint32_t generation() const { return _generation; }
  char activeBank() const { return _activeBank; }
  Result lastResult() const { return _last; }
  static const char* resultText(Result r);

private:
  static constexpr uint8_t MAX_BLOCKS = 24;
  static constexpr uint32_t MANIFEST_MAGIC = 0x43465332UL; // CFS2
  static constexpr uint32_t BLOCK_MAGIC = 0x43464232UL;    // CFB2
  static constexpr uint16_t FORMAT_VERSION = 2;

  struct Block { char name[12]; uint16_t version; void* data; uint32_t size; };
  struct ManifestHeader { uint32_t magic; uint16_t formatVersion; uint16_t blockCount; uint32_t generation; uint32_t entriesCrc; };
  struct ManifestEntry { char name[12]; uint16_t version; uint16_t index; uint32_t size; uint32_t dataCrc; };
  struct BlockHeader { uint32_t magic; uint16_t formatVersion; uint16_t version; uint32_t generation; uint32_t size; uint32_t dataCrc; };
  struct BankState { bool present=false, valid=false; uint32_t generation=0, bytes=0; uint8_t compatible=0, incompatible=0, missing=0; };

  char _ns[16];
  char _partition[17];
  Block _blocks[MAX_BLOCKS];
  uint8_t _blockCount=0;
  bool _begun=false;
  uint32_t _generation=0;
  char _activeBank='-';
  Result _last=Result::EMPTY;
  BankState _a, _b;

  static uint32_t crc32(const uint8_t* data, size_t len);
  static void blockKey(char bank, uint8_t index, char out[8]);
  static const char* manifestKey(char bank);
  bool readKey(const char* key, uint8_t*& data, size_t& len) const;
  bool writeKey(const char* key, const uint8_t* data, size_t len) const;
  bool removeKey(const char* key) const;
  bool writeBlock(char bank, uint8_t index, uint32_t generation, ManifestEntry& entry) const;
  bool readBlock(char bank, const ManifestEntry& entry, void* dst, bool apply, Result& r) const;
  bool writeManifest(char bank, uint32_t generation, const ManifestEntry* entries, uint8_t count) const;
  bool readManifest(char bank, ManifestHeader& h, ManifestEntry*& entries, size_t& bytes, Result& r) const;
  BankState inspectBank(char bank, bool apply, Result* result=nullptr);
};
