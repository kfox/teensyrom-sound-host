// SPDX-License-Identifier: MIT
//
// The Commodore Sound Expander as the C64 sees it in IO2: its port decode, the
// OPL address latch, and the status and keyboard reads. Runs on the PHI2 path.
#pragma once

#include <stdint.h>

#include "OplTimers.h"
#include "SfxKeyboard.h"
#include "SfxWriteQueue.h"

class SfxDevice
{
public:
   void begin(uint32_t StampHz)
   {
      Timers.begin(StampHz);
      Keyboard.begin(StampHz);
   }

   // Address is the low byte of the $DFxx address, here and below.
   static bool answersWrite(uint8_t Address)
   {
      const uint8_t Port = Address & DecodedLines;
      return Port == PortAddress || Port == PortData;
   }

   static bool answersRead(uint8_t Address)
   {
      const uint8_t Port = Address & DecodedLines;
      return Port == PortStatus || isKeyboardRow(Port);
   }

   void write(uint8_t Address, uint8_t Value, uint32_t Now)
   {
      if ((Address & DecodedLines) == PortAddress)
      {
         Selected = Value;
         return;
      }
      Timers.write(Selected, Value, Now);
      Writes.push({Now, Selected, Value});
   }

   uint8_t read(uint8_t Address) const
   {
      return isKeyboardRow(Address & DecodedLines) ? Keyboard.readRow(Address & RowLines) : Timers.status();
   }

   void finishRead(uint8_t Address, uint32_t Now)
   {
      if (isKeyboardRow(Address & DecodedLines)) Keyboard.finishRead(Address & RowLines, Now);
   }

   void busCycle(uint32_t Now) { Timers.advance(Now); }

   SfxWriteQueue Writes;
   SfxKeyboard Keyboard;

private:
   // VICE's decode of the OPL ports, mirrored every 128 bytes. A real board
   // looks only at A3-A5 and would answer over a second SID at $DF00.
   static constexpr uint8_t DecodedLines = 0x7F;
   static constexpr uint8_t PortAddress = 0x40, PortData = 0x50, PortStatus = 0x60;
   static constexpr uint8_t KeyboardFirstRow = 0x08, KeyboardLastRow = 0x0F;
   static constexpr uint8_t RowLines = 0x07;

   static bool isKeyboardRow(uint8_t Port) { return Port >= KeyboardFirstRow && Port <= KeyboardLastRow; }

   OplTimers Timers;
   uint8_t Selected = 0;
};
