// SPDX-License-Identifier: MIT
//
// The Hearsay 1000 as the C64 sees it: a 16 KB ROM at $8000-$BFFF that an access
// to $DF40-$DF7F switches in and one to $DE00-$DEFF switches out, and the speech
// chip at $DF84-$DF87. Runs on the PHI2 path.
#pragma once

#include <stdint.h>

#include "Sp1000Port.h"

class HearsayDevice
{
public:
   static constexpr uint32_t RomHalfBytes = 0x2000;

   void reset()
   {
      RomIn = false;
      Speech.writeControl(0);
   }

   // Addresses are the low byte of $DFxx.
   static bool switchesRomIn(uint8_t Address) { return (Address & 0xC0) == 0x40; }
   static bool isChip(uint8_t Address) { return (Address & 0xFC) == 0x84; }

   void switchRom(bool In) { RomIn = In; }

   // /GAME and /EXROM go together.
   bool linesAreLow() const { return RomIn; }

   void writeChip(uint8_t Address, uint8_t Value)
   {
      switch (Address & 3)
      {
         case 0: Speech.writeControl(Value); break;
         case 1: Speech.selectParameter(Value); break;
         default: Speech.writeParameter(Value, Address & 1); break;
      }
   }

   // What the chip hears is not emulated, so its parameters read as silence.
   uint8_t readChip(uint8_t Address) const { return isStatus(Address) ? Speech.status() : 0; }

   void finishChipRead(uint8_t Address)
   {
      if (isStatus(Address)) Speech.clearTimerFlags();
   }

   void busCycle() { Speech.prepareStatus(); }

   Sp1000Port Speech;

private:
   static bool isStatus(uint8_t Address) { return (Address & 3) == 0; }

   bool RomIn = false;
};
