// SPDX-License-Identifier: MIT
//
// Runs the Speech 64's SP0256 in step with the CPU clock, one 48 kHz sample at a
// time because the C64 waits for the end of each allophone.
#pragma once

#include <stdint.h>

#include "AllophonePort.h"
#include "Sp0256.h"
#include "Speech64Device.h"

class AllophoneRenderer
{
public:
   static constexpr uint32_t SampleRate = 48000;

   // StampHz is a whole multiple of SampleRate.
   void begin(const uint8_t *ChipRom, uint32_t StampHz, uint32_t Now)
   {
      Chip.begin(ChipRom);
      StampsPerSample = StampHz / SampleRate;
      SampleAt = Now;
   }

   void setBusHz(uint32_t BusHz) { this->BusHz = BusHz; }

   void reset() { Chip.reset(); }

   bool sampleIsDue(uint32_t Now) const { return (int32_t)(Now - SampleAt) >= (int32_t)StampsPerSample; }

   // ClockSteps as in Speech64Device.
   int16_t renderSample(AllophonePort &Port, uint32_t ClockSteps)
   {
      SampleAt += StampsPerSample;
      const uint32_t Advance = BusHz * ClockSteps;
      ChipPhase += Advance;
      if (ChipPhase < PhasePerChipSample) return output(Level);

      ChipPhase -= PhasePerChipSample;
      const float NewShare = (float)ChipPhase / Advance;
      const int16_t Before = Level;
      Level = Chip.sample([&Port](uint8_t &Allophone) { return Port.take(Allophone); });
      Port.setChipStandsBy(Chip.standsBy());
      return output(Before + (Level - Before) * NewShare);
   }

private:
   static constexpr float FilterShare = 0.0658f;   // the cartridge's low-pass at 48 kHz: 520 Hz, fitted to a recording of one
   static constexpr float Gain = 8;                // the loudest allophone then reaches two thirds of full scale

   int16_t output(float Sample)
   {
      Filtered += FilterShare * (Sample - Filtered);
      return (int16_t)(Filtered * Gain);
   }

   static constexpr uint32_t PhasePerChipSample = Sp0256::ClocksPerSample * Speech64Device::ClockDivider * SampleRate;

   Sp0256 Chip;
   uint32_t SampleAt = 0, StampsPerSample = 0;
   uint32_t BusHz = 0, ChipPhase = 0;
   int16_t Level = 0;
   float Filtered = 0;
};
