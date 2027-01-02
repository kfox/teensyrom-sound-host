// SPDX-License-Identifier: MIT
//
// A DigiMax: a TLC7226, four 8-bit DACs in one chip, two to each side. The first
// version hangs on the C64's user port, which is CIA 2; a later one is a cartridge
// at $DE00. Both are driven by writes alone.
#pragma once

#include <stdint.h>

class DigiMax
{
public:
   static constexpr uint16_t UserPortFirst = 0xDD00, UserPortLast = 0xDD03;
   static constexpr uint16_t CartridgeFirst = 0xDE00, CartridgeLast = 0xDE03;
   static constexpr int32_t SideMax = 2 * 255;

   void write(uint16_t Address, uint8_t Data)
   {
      if (Address >= CartridgeFirst) Dac[Address - CartridgeFirst] = Data;
      else writeCia(Address - UserPortFirst, Data);
   }

   // By the schematic of its designer, whose test program agrees. MAME has A and B swapped.
   int32_t left() const { return Dac[0] + Dac[3]; }
   int32_t right() const { return Dac[1] + Dac[2]; }

private:
   enum CiaRegister { PortA, PortB, DirectionA, DirectionB };

   void writeCia(uint32_t Register, uint8_t Data)
   {
      Cia[Register] = Data;
      if (Register == PortB) Dac[selectedDac()] = pins(PortB, DirectionB);   // the CIA's /PC2 is the chip's /WR
   }

   // PA2 is the chip's A0. Its A1 is the serial bus's ATN line, which is PA3 inverted.
   uint32_t selectedDac() const
   {
      const uint8_t Pins = pins(PortA, DirectionA);
      return (Pins >> 2 & 1) | (~Pins >> 2 & 2);
   }

   // A pin that is not an output is pulled high.
   uint8_t pins(CiaRegister Port, CiaRegister Direction) const { return Cia[Port] | (uint8_t)~Cia[Direction]; }

   uint8_t Cia[4] = {};
   uint8_t Dac[4] = {};
};
