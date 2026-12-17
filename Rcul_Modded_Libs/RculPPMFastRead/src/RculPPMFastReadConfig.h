#pragma once
// Edit this file (library-wide settings, not just the sketch).
#ifndef RCUL_PPM_FAST_MAX_CHANNELS
#define RCUL_PPM_FAST_MAX_CHANNELS 16
#endif
// 0: all channels; 1: retain just the channel selected by trackChId().
#ifndef RCUL_PPM_FAST_SINGLE_CHANNEL
#define RCUL_PPM_FAST_SINGLE_CHANNEL 0
#endif
// 0: Arduino external interrupts only (recommended for D2).
// 1: also support PCINT via recent RC Navy TinyPinChange (with UnregisterIsr).
#ifndef RCUL_PPM_FAST_PCINT
#define RCUL_PPM_FAST_PCINT 0
#endif
#ifndef RCUL_PPM_FAST_MIN_US
#define RCUL_PPM_FAST_MIN_US 600U
#endif
#ifndef RCUL_PPM_FAST_MAX_US
#define RCUL_PPM_FAST_MAX_US 2400U
#endif
#ifndef RCUL_PPM_FAST_SYNC_US
#define RCUL_PPM_FAST_SYNC_US 3000U
#endif
