// SPDX-License-Identifier: MIT
//
// The two ROMs in an .s64 file: the Speech 64's own, then its speech chip's.
#pragma once

#include <stdint.h>

#include "Sp0256.h"
#include "Speech64Device.h"

struct Speech64Roms
{
   uint8_t Cartridge[Speech64Device::RomBytes];
   uint8_t Chip[Sp0256::RomBytes];

   // Dumps of the chip go around with the bits of each byte in either order. False for any other data:
   // the chip's sequencer could then run forever.
   bool prepareChip()
   {
      if (checksum(Chip) == FirstBitHighest) for (uint8_t &Byte : Chip) Byte = reversed(Byte);
      return checksum(Chip) == FirstBitLowest;
   }

private:
   static constexpr uint32_t FirstBitLowest = 0xB504AC15, FirstBitHighest = 0xDF8DE0B0;   // CRC-32
   static constexpr uint32_t CrcPolynomial = 0xEDB88320;

   static uint8_t reversed(uint8_t Byte)
   {
      uint8_t Reversed = 0;
      for (uint32_t Bit = 0; Bit < 8; Bit++) Reversed |= (Byte >> Bit & 1) << (7 - Bit);
      return Reversed;
   }

   template <uint32_t Count>
   static uint32_t checksum(const uint8_t (&Bytes)[Count])
   {
      uint32_t Crc = ~0u;
      for (const uint8_t Byte : Bytes)
      {
         Crc ^= Byte;
         for (uint32_t Bit = 0; Bit < 8; Bit++) Crc = Crc >> 1 ^ (Crc & 1 ? CrcPolynomial : 0);
      }
      return ~Crc;
   }
};
