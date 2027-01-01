// SPDX-License-Identifier: MIT
//
// The Currah Speech 64 as the C64 sees it: the speech chip at $DE00-$DEFF, and a
// ROM that takes the place of BASIC's each time the C64 reads $A7F0. BASIC itself
// reads it for every statement. Runs on the PHI2 path.
#pragma once

#include <stdint.h>

#include "AllophonePort.h"

class Speech64Device
{
public:
   static constexpr uint32_t RomBytes = 0x2000;
   static constexpr uint32_t ClockDivider = 4;   // the chip's clock is the bus clock * clockSteps() / ClockDivider

   void reset()
   {
      RomIn = false;
      ClockSteps = HighVoice;
   }

   static bool switchesRom(uint16_t Address, bool R_Wn) { return Address == SwitchAddress && R_Wn; }

   // The ROM holds the other half of each switch, so the byte at $A7F0 still comes from where the C64 was reading.
   void switchRom() { RomIn = !RomIn; }

   // /GAME and /EXROM are tied together.
   bool linesAreLow() const { return RomIn; }

   // Address is the low byte of the $DExx address.
   void write(uint8_t Address, uint8_t Value)
   {
      ClockSteps = (Address & LowVoiceLine ? LowVoice : HighVoice) + (Value & IntonationBit ? 1 : 0);
      Speech.write(Value & AllophoneMask);
   }

   uint8_t read() const { return Speech.standsBy() ? StandbyBit : 0; }

   uint32_t clockSteps() const { return ClockSteps; }

   AllophonePort Speech;

private:
   static constexpr uint16_t SwitchAddress = 0xA7F0;
   static constexpr uint8_t LowVoiceLine = 0x01;
   static constexpr uint8_t AllophoneMask = 0x3F, IntonationBit = 0x80, StandbyBit = 0x80;
   static constexpr uint8_t HighVoice = 14, LowVoice = 10;   // measured on a cartridge

   bool RomIn = false;
   volatile uint8_t ClockSteps = HighVoice;
};
