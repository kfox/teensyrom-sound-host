// SPDX-License-Identifier: MIT
//
// Runs the Hearsay 1000's SP1000 in step with the CPU clock, one 48 kHz sample at
// a time because the C64 counts the chip's timer to pace its speech.
#pragma once

#include <stdint.h>

#include "Sp1000.h"

class HearsayRenderer
{
public:
   static constexpr uint32_t SampleRate = 48000;

   // StampHz is a whole multiple of SampleRate.
   void begin(uint32_t StampHz, uint32_t Now)
   {
      StampsPerSample = StampHz / SampleRate;
      SampleAt = Now;
   }

   bool sampleIsDue(uint32_t Now) const { return (int32_t)(Now - SampleAt) >= (int32_t)StampsPerSample; }

   int16_t renderSample(Sp1000Port &Port)
   {
      SampleAt += StampsPerSample;
      ChipPhase += ChipHz;
      const uint32_t PhasePerChipSample = Chip.clocksPerSample(Port) * SampleRate;
      if (ChipPhase < PhasePerChipSample) return output(Level);

      ChipPhase -= PhasePerChipSample;
      const float NewShare = (float)ChipPhase / ChipHz;
      const float Before = Level;
      Level = Chip.sample(Port);
      return output(Before + (Level - Before) * NewShare);
   }

private:
   // Measured on a cartridge, from its sample rate. The datasheet's chip runs at 3579545 Hz.
   static constexpr uint32_t ChipHz = 3616231;

   // The cartridge's low-pass at 48 kHz, as fitted to a recording of one: poles at 289 and 1476 Hz.
   static constexpr float FirstShare = 0.0371f, SecondShare = 0.1757f;
   static constexpr float FullScale = 32767;

   int16_t output(float Sample)
   {
      First += FirstShare * (Sample - First);
      Second += SecondShare * (First - Second);
      return (int16_t)(Second * FullScale);
   }

   Sp1000 Chip;
   uint32_t SampleAt = 0, StampsPerSample = 0;
   uint32_t ChipPhase = 0;
   float Level = 0, First = 0, Second = 0;
};
