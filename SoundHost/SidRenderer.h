// SPDX-License-Identifier: GPL-2.0-or-later
//
// Plays the C64's writes to the SID on reSID, each at the bus cycle it arrived
// in, and samples it at the output rate. After Wes Biggs's teensyrom-snoop.
#pragma once

#include <stdint.h>

#include "sid.h"

class SidRenderer
{
public:
   static constexpr uint32_t SampleRate = 48000;
   static constexpr uint32_t BlockSamples = 64;
   static constexpr uint32_t NtscHz = 1022727, PalHz = 985248;

   // StampHz is a whole multiple of SampleRate.
   void begin(reSID::chip_model Model, uint32_t StampHz, uint32_t Now)
   {
      this->StampHz = StampHz;
      StampsPerSample = StampHz / SampleRate;
      ClockedTo = SampleAt = Now;
      CycleFraction = StampHz / 2;   // rounds a stamp to the nearest cycle
      Chip = new reSID::SID;
      Chip->set_chip_model(Model);
      Chip->reset();
   }

   void setBusHz(uint32_t BusHz) { this->BusHz = BusHz; }

   bool blockIsDue(uint32_t Now) const
   {
      return (int32_t)(Now - SampleAt) >= (int32_t)(BlockSamples * StampsPerSample);
   }

   // Queue is the core's WriteSnoop.
   template <typename Queue>
   void renderBlock(Queue &Writes, int16_t (&Out)[BlockSamples])
   {
      for (int16_t &Sample : Out)
      {
         applyWritesUpTo(SampleAt, Writes);
         clockTo(SampleAt);
         Sample = (int16_t)Chip->output();
         SampleAt += StampsPerSample;
      }
   }

private:
   static constexpr uint8_t RegisterLines = 0x1F;

   template <typename Queue>
   void applyWritesUpTo(uint32_t Until, Queue &Writes)
   {
      while (const auto *Write = Writes.front())
      {
         if ((int32_t)(Until - Write->Stamp) < 0) return;
         clockTo(Write->Stamp);
         Chip->write(Write->Address & RegisterLines, Write->Data);
         Writes.pop();
      }
   }

   void clockTo(uint32_t Stamp)
   {
      const uint64_t Elapsed = (uint64_t)(Stamp - ClockedTo) * BusHz + CycleFraction;
      ClockedTo = Stamp;
      CycleFraction = (uint32_t)(Elapsed % StampHz);
      Chip->clock((reSID::cycle_count)(Elapsed / StampHz));
   }

   reSID::SID *Chip = nullptr;
   uint32_t StampHz = 0, StampsPerSample = 0;
   uint32_t SampleAt = 0, ClockedTo = 0;
   uint32_t BusHz = NtscHz;
   uint32_t CycleFraction = 0;   // in units of 1/StampHz
};
