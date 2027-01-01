// SPDX-License-Identifier: MIT
//
// Turns queued register writes into samples at the chip's own rate, applying
// each write at the sample it arrived in.
#pragma once

#include <stdint.h>

#include "OplTimers.h"
#include "SfxWriteQueue.h"
#include "emu8950.h"

enum class OplModel : uint8_t { YM3526 = 1, YM3812 = 2 };   // OPL_setChipType()'s numbering

class SfxRenderer
{
public:
   static constexpr uint32_t MasterClocksPerSample = 72;
   static constexpr uint32_t SampleRate = OplTimers::MasterClockHz / MasterClocksPerSample;
   static constexpr uint32_t BlockSamples = 64;

   bool begin(OplModel Model, uint32_t StampHz, uint32_t Now)
   {
      const uint64_t StampsPerSample = (uint64_t)StampHz * MasterClocksPerSample;
      Step = (uint32_t)(StampsPerSample / OplTimers::MasterClockHz);
      StepRemainder = (uint32_t)(StampsPerSample % OplTimers::MasterClockHz);
      Remainder = 0;
      SampleAt = Now;

      // A clock that is not a whole multiple of the rate makes emu8950 skip a sample about once a second.
      Chip = OPL_new(SampleRate * MasterClocksPerSample, SampleRate);
      if (!Chip) return false;
      OPL_setChipType(Chip, (uint8_t)Model);
      return true;
   }

   bool blockIsDue(uint32_t Now) const { return (int32_t)(Now - SampleAt) >= (int32_t)(BlockSamples * (Step + 1)); }

   void renderBlock(SfxWriteQueue &Writes, int16_t (&Out)[BlockSamples])
   {
      for (int16_t &Sample : Out)
      {
         applyWritesUpTo(SampleAt, Writes);
         Sample = OPL_calc(Chip);
         advanceSample();
      }
   }

private:
   void applyWritesUpTo(uint32_t Until, SfxWriteQueue &Writes)
   {
      while (const SfxWrite *Write = Writes.front())
      {
         if ((int32_t)(Until - Write->Stamp) < 0) return;
         OPL_writeReg(Chip, Write->Register, Write->Value);
         Writes.pop();
      }
   }

   void advanceSample()
   {
      SampleAt += Step;
      Remainder += StepRemainder;
      if (Remainder < OplTimers::MasterClockHz) return;
      Remainder -= OplTimers::MasterClockHz;
      SampleAt++;
   }

   OPL *Chip = nullptr;
   uint32_t SampleAt = 0, Step = 0, StepRemainder = 0, Remainder = 0;
};
