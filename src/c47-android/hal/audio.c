// SPDX-License-Identifier: GPL-3.0-only
// SPDX-FileCopyrightText: Copyright The C47 Authors

#include "c47.h"

#pragma GCC diagnostic ignored "-Wunused-parameter"

// Defined in app/src/main/cpp/native-lib.cpp. Calls back into the Kotlin
// TonePlayer on the engine thread; blocks ~250ms so fnBeep's four sequential
// _tonePlay calls don't overlap (matches DMCP's start_buzzer + sys_delay(250)
// + stop_buzzer in c47-dmcp/hal/audio.c).
extern void c47_android_play_tone(uint32_t millihertz);

void audioTone(uint32_t frequency) {
  c47_android_play_tone(frequency);
}
void fnSetVolume(uint16_t volume) {}
uint16_t getBeepVolume(void) { return NOVAL; }
void fnGetVolume(uint16_t unusedButMandatoryParameter) {}
void fnVolumeUp(uint16_t unusedButMandatoryParameter) {}
void fnVolumeDown(uint16_t unusedButMandatoryParameter) {}
void fnBuzz(uint16_t unusedButMandatoryParameter) {}
void fnPlay(uint16_t unusedButMandatoryParameter) {}