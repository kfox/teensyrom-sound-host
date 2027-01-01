// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Joseph Zbiciak, Tim Lindner
// Copyright (c) 2026-2027 Kelly Fox
//
// The General Instrument SP0256 speech synthesizer with the 2 KB of speech in an
// SP0256-AL2: a 12-pole filter, and the sequencer that loads it. Ported from MAME's
// sp0256.cpp one sample at a time, without the FIFO that the Intellivoice feeds,
// see LICENSE.sp0256.
#pragma once

#include <stdint.h>

class Sp0256
{
public:
   static constexpr uint32_t ClocksPerSample = 312;
   static constexpr uint32_t RomBytes = 0x800;

   // Rom has each byte's first bit in bit 0.
   void begin(const uint8_t *Rom) { this->Rom = Rom; }

   void reset()
   {
      const uint8_t *const Kept = Rom;
      *this = Sp0256();
      Rom = Kept;
   }

   // One output sample. NextAddress(uint8_t &) gives the address to speak from when one waits, or false;
   // it is asked only while the chip stands by.
   template <typename Source>
   int16_t sample(Source &&NextAddress)
   {
      int16_t Level;
      do
      {
         if (RepeatsLeft <= 0) runSequencer(NextAddress);
      } while (!synthesize(Level));
      return Level;
   }

   bool standsBy() const { return Halted; }

private:
   enum Register : uint8_t { Amplitude, Period, R0, F0, R1, F1, R2, F2, R3, F3, R4, F4, R5, F5, AmplitudeStep, PeriodStep, Registers };
   enum Update : uint8_t { Load, Delta, HighBits, ClearLast, ClearAll };   // the last clears, then loads

   struct Field { uint8_t Bits, Shift, Into; Update How; };
   struct FieldRange { uint8_t First, Count; };

   static constexpr uint32_t Stages = 6;
   static constexpr int32_t PausePeriod = 64, NoisePeriod = 64;
   static constexpr uint32_t RomStart = 0x1000;
   static constexpr uint32_t BitsPerByte = 8;

   enum Opcode : uint8_t { Return = 0x0, SetMode = 0x1, Call = 0xD, Jump = 0xE, Pause = 0xF };   // as read, first bit lowest

   static constexpr Field Fields[] = {
      {0, 0, 0, ClearAll}, {8, 0, Amplitude, ClearAll}, {8, 0, Period, Load}, {8, 0, R0, Load}, {8, 0, F0, Load},
      {8, 0, R1, Load}, {8, 0, F1, Load}, {8, 0, R2, Load}, {8, 0, F2, Load}, {8, 0, R3, Load}, {8, 0, F3, Load},
      {8, 0, R4, Load}, {8, 0, F4, Load}, {8, 0, R5, Load}, {8, 0, F5, Load}, {8, 0, AmplitudeStep, Load},
      {8, 0, PeriodStep, Load},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {4, 3, R3, Load}, {6, 2, F3, Load}, {7, 1, R4, Load},
      {6, 2, F4, Load}, {8, 0, R5, Load}, {8, 0, F5, Load},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {6, 1, R3, Load}, {7, 1, F3, Load}, {8, 0, R4, Load},
      {8, 0, F4, Load}, {8, 0, R5, Load}, {8, 0, F5, Load},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {6, 2, F3, HighBits}, {6, 2, F4, HighBits}, {8, 0, F5, HighBits},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {7, 1, F3, HighBits}, {8, 0, F4, HighBits}, {8, 0, F5, HighBits},
      {4, 2, Amplitude, Delta}, {5, 0, Period, Delta}, {3, 4, R0, Delta}, {3, 3, F0, Delta}, {3, 4, R1, Delta},
      {3, 3, F1, Delta}, {3, 4, R2, Delta}, {3, 3, F2, Delta}, {3, 3, R3, Delta}, {4, 2, F3, Delta},
      {4, 1, R4, Delta}, {4, 2, F4, Delta}, {5, 0, R5, Delta}, {5, 0, F5, Delta},
      {4, 2, Amplitude, Delta}, {5, 0, Period, Delta}, {4, 1, R0, Delta}, {4, 2, F0, Delta}, {4, 1, R1, Delta},
      {4, 2, F1, Delta}, {4, 1, R2, Delta}, {4, 2, F2, Delta}, {4, 1, R3, Delta}, {5, 1, F3, Delta},
      {5, 0, R4, Delta}, {5, 0, F4, Delta}, {5, 0, R5, Delta}, {5, 0, F5, Delta},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {5, 3, F0, HighBits}, {5, 3, F1, HighBits}, {5, 3, F2, HighBits},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {6, 2, F0, HighBits}, {6, 2, F1, HighBits}, {6, 2, F2, HighBits},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {3, 4, R0, Load}, {5, 3, F0, Load}, {3, 4, R1, Load},
      {5, 3, F1, Load}, {3, 4, R2, Load}, {5, 3, F2, Load}, {4, 3, R3, Load}, {6, 2, F3, Load}, {7, 1, R4, Load},
      {6, 2, F4, Load}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {6, 1, R0, Load}, {6, 2, F0, Load}, {6, 1, R1, Load},
      {6, 2, F1, Load}, {6, 1, R2, Load}, {6, 2, F2, Load}, {6, 1, R3, Load}, {7, 1, F3, Load}, {8, 0, R4, Load},
      {8, 0, F4, Load}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
      {4, 2, Amplitude, Delta}, {5, 0, Period, Delta}, {3, 3, R3, Delta}, {4, 2, F3, Delta}, {4, 1, R4, Delta},
      {4, 2, F4, Delta}, {5, 0, R5, Delta}, {5, 0, F5, Delta},
      {4, 2, Amplitude, Delta}, {5, 0, Period, Delta}, {4, 1, R3, Delta}, {5, 1, F3, Delta}, {5, 0, R4, Delta},
      {5, 0, F4, Delta}, {5, 0, R5, Delta}, {5, 0, F5, Delta},
      {6, 2, Amplitude, Load}, {8, 0, Period, Load},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {3, 4, R0, Load}, {5, 3, F0, Load}, {3, 4, R1, Load},
      {5, 3, F1, Load}, {3, 4, R2, Load}, {5, 3, F2, Load}, {4, 3, R3, Load}, {6, 2, F3, Load}, {7, 1, R4, Load},
      {6, 2, F4, Load}, {8, 0, R5, Load}, {8, 0, F5, Load}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
      {6, 2, Amplitude, ClearAll}, {8, 0, Period, Load}, {6, 1, R0, Load}, {6, 2, F0, Load}, {6, 1, R1, Load},
      {6, 2, F1, Load}, {6, 1, R2, Load}, {6, 2, F2, Load}, {6, 1, R3, Load}, {7, 1, F3, Load}, {8, 0, R4, Load},
      {8, 0, F4, Load}, {8, 0, R5, Load}, {8, 0, F5, Load}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {8, 0, Period, Load}, {5, 3, F0, HighBits}, {5, 3, F1, HighBits},
      {5, 3, F2, HighBits}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
      {0, 0, 0, ClearLast}, {6, 2, Amplitude, Load}, {8, 0, Period, Load}, {6, 2, F0, HighBits}, {6, 2, F1, HighBits},
      {6, 2, F2, HighBits}, {5, 0, AmplitudeStep, Load}, {5, 0, PeriodStep, Load},
   };

   // By opcode, then by the mode's two bits.
   static constexpr FieldRange FieldsOf[16][4] = {
      {{0, 0}, {0, 0}, {0, 0}, {0, 0}},   // 0000
      {{0, 0}, {0, 0}, {0, 0}, {0, 0}},   // 1000
      {{17, 6}, {17, 8}, {25, 6}, {25, 8}},   // 0100
      {{81, 12}, {127, 14}, {95, 12}, {143, 14}},   // 1100
      {{81, 14}, {127, 16}, {95, 14}, {143, 16}},   // 0010
      {{71, 5}, {72, 4}, {76, 5}, {77, 4}},   // 1010
      {{33, 4}, {34, 4}, {38, 4}, {39, 4}},   // 0110
      {{125, 2}, {125, 2}, {125, 2}, {125, 2}},   // 1110
      {{1, 14}, {1, 16}, {1, 14}, {1, 16}},   // 0001
      {{43, 12}, {43, 14}, {57, 12}, {57, 14}},   // 1001
      {{159, 6}, {160, 5}, {167, 6}, {168, 5}},   // 0101
      {{109, 6}, {109, 8}, {117, 6}, {117, 8}},   // 1101
      {{159, 8}, {160, 7}, {167, 8}, {168, 7}},   // 0011
      {{0, 0}, {0, 0}, {0, 0}, {0, 0}},   // 1011
      {{0, 0}, {0, 0}, {0, 0}, {0, 0}},   // 0111
      {{0, 1}, {0, 1}, {0, 1}, {0, 1}},   // 1111
   };

   // From an SP0250 data sheet.
   static constexpr int16_t Coefficients[128] = {
      0, 9, 17, 25, 33, 41, 49, 57, 65, 73, 81, 89, 97, 105, 113, 121,
      129, 137, 145, 153, 161, 169, 177, 185, 193, 201, 209, 217, 225, 233, 241, 249,
      257, 265, 273, 281, 289, 297, 301, 305, 309, 313, 317, 321, 325, 329, 333, 337,
      341, 345, 349, 353, 357, 361, 365, 369, 373, 377, 381, 385, 389, 393, 397, 401,
      405, 409, 413, 417, 421, 425, 427, 429, 431, 433, 435, 437, 439, 441, 443, 445,
      447, 449, 451, 453, 455, 457, 459, 461, 463, 465, 467, 469, 471, 473, 475, 477,
      479, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493, 494, 495,
      496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511,
   };

   static constexpr uint32_t reverseBits(uint32_t Value, uint32_t Width)
   {
      uint32_t Reversed = 0;
      for (; Width; Width--, Value >>= 1) Reversed = Reversed << 1 | (Value & 1);
      return Reversed;
   }

   uint32_t romByte(uint32_t Address) const
   {
      const uint32_t Offset = (Address & 0xFFFF) - RomStart;
      return Offset < RomBytes ? Rom[Offset] : 0;
   }

   uint32_t readBits(uint32_t Count)
   {
      const uint32_t Address = BitAddress / BitsPerByte;
      const uint32_t Bits = (romByte(Address) | romByte(Address + 1) << BitsPerByte) >> (BitAddress % BitsPerByte);
      BitAddress += Count;
      return Bits & ((1u << Count) - 1);
   }

   template <typename Source>
   void runSequencer(Source &&NextAddress)
   {
      while (RepeatsLeft <= 0)
      {
         if (Halted && !wake(NextAddress)) return;
         const uint8_t Argument = (uint8_t)readBits(4), Code = (uint8_t)readBits(4);
         const uint8_t ModeNow = Mode;
         if (Code != SetMode) Mode &= ModeBits;
         switch (Code)
         {
            case Return: Argument ? setPage(Argument) : returnOrHalt(); break;
            case Call:
            case Jump: branch(Argument, Code == Call); break;
            case SetMode: Mode = (uint8_t)((Argument & 8) >> 2 | (Argument & 4) | (Argument & 3) << 4); break;
            default: loadFilter(Code, Argument | (ModeNow & RepeatHighBits)); break;
         }
      }
   }

   template <typename Source>
   bool wake(Source &&NextAddress)
   {
      for (uint8_t &Value : R) Value = 0;
      uint8_t Address;
      if (!NextAddress(Address))
      {
         RepeatsLeft = 1;
         return false;
      }
      BitAddress = RomStart * BitsPerByte | (uint32_t)Address * 2 * BitsPerByte;
      Halted = false;
      return true;
   }

   void setPage(uint8_t Argument) { Page = reverseBits(Argument, 4) * PageBytes * BitsPerByte; }

   void returnOrHalt()
   {
      Halted = !ReturnTo;
      BitAddress = ReturnTo;
      ReturnTo = 0;
   }

   void branch(uint8_t Argument, bool Returns)
   {
      const uint32_t Target = Page | reverseBits(Argument, 4) << 11 | reverseBits(readBits(8), 8) << 3;
      if (Returns) ReturnTo = (BitAddress + BitsPerByte - 1) & ~(BitsPerByte - 1);
      BitAddress = Target;
   }

   void loadFilter(uint8_t Code, uint8_t Repeats)
   {
      if (!Repeats) return;
      RepeatsLeft = Repeats + 1;   // the first pulse, which comes at once, counts one down
      const FieldRange &Range = FieldsOf[Code][(Mode & ModeBits) >> 1 & 3];
      for (uint32_t Num = Range.First; Num < (uint32_t)Range.First + Range.Count; Num++) update(Fields[Num]);
      if (Code == Pause) R[Period] = PausePeriod;
      decode();
   }

   void update(const Field &To)
   {
      if (To.How == ClearLast) R[R5] = R[F5] = 0;
      if (To.How == ClearAll) for (uint8_t &Value : R) Value = 0;
      if (!To.Bits) return;

      uint32_t Value = readBits(To.Bits);
      if (To.How == Delta && Value >> (To.Bits - 1)) Value |= ~0u << To.Bits;
      Value <<= To.Shift;
      if (To.How == Delta) Value += R[To.Into];
      if (To.How == HighBits) Value |= R[To.Into] & ((1u << To.Shift) - 1);
      R[To.Into] = (uint8_t)Value;
   }

   void decode()
   {
      decodePulse();
      SamplesToPulse = 0;
      for (uint32_t Stage = 0; Stage < Stages; Stage++)
      {
         Radius[Stage] = coefficient(R[R0 + 2 * Stage]);
         Frequency[Stage] = coefficient(R[F0 + 2 * Stage]);
      }
      Glides = R[AmplitudeStep] || R[PeriodStep];
   }

   void decodePulse()
   {
      Strength = (int16_t)((R[Amplitude] & 0x1F) << (R[Amplitude] >> 5));
      PulsePeriod = R[Period];
   }

   static int16_t coefficient(uint8_t Code)
   {
      return Code & 0x80 ? Coefficients[-Code & 0x7F] : (int16_t)-Coefficients[Code];
   }

   // False when the last repeat ended and there is no sample.
   bool synthesize(int16_t &Level)
   {
      const int16_t Excitation = excite();
      if (RepeatsLeft <= 0) return false;
      Level = filter(Excitation);
      return true;
   }

   // A period of 0 is noise. Both kinds last one sample more than the number that sets them, as measured on a chip.
   int16_t excite()
   {
      const bool Noise = !PulsePeriod, Starts = SamplesToPulse <= 0;
      const int16_t Now = Noise ? noise() : Starts ? Strength : 0;
      if (Starts)
      {
         SamplesToPulse = Noise ? NoisePeriod : PulsePeriod;
         beginPeriod();
      }
      else SamplesToPulse--;
      return Now;
   }

   int16_t noise()
   {
      const bool Bit = Random & 1;
      Random = Random >> 1 ^ (Bit ? NoiseTaps : 0);
      return Bit ? Strength : -Strength;
   }

   void beginPeriod()
   {
      RepeatsLeft--;
      for (uint32_t Stage = 0; Stage < Stages; Stage++) Delayed[Stage][0] = Delayed[Stage][1] = 0;
      if (!Glides) return;
      R[Amplitude] += R[AmplitudeStep];
      R[Period] += R[PeriodStep];
      decodePulse();
   }

   int16_t filter(int16_t Sample)
   {
      for (uint32_t Stage = 0; Stage < Stages; Stage++)
      {
         const int32_t Feedback = Radius[Stage] * Delayed[Stage][1] + 2 * Frequency[Stage] * Delayed[Stage][0];
         Sample = (int16_t)(Sample + Feedback / CoefficientScale);   // rounding down instead would leave soft vowels ringing
         Delayed[Stage][1] = Delayed[Stage][0];
         Delayed[Stage][0] = Sample;
      }
      return (Sample > Loudest ? Loudest : Sample < -Loudest - 1 ? -Loudest - 1 : Sample) * FullScale;
   }

   static constexpr uint8_t ModeBits = 0x0F, RepeatHighBits = 0x30;
   static constexpr uint32_t PageBytes = 0x1000;
   static constexpr uint32_t NoiseTaps = 0x4001;
   static constexpr int32_t CoefficientScale = 512;
   static constexpr int16_t Loudest = 8191, FullScale = 4;

   const uint8_t *Rom = nullptr;
   uint32_t BitAddress = 0, ReturnTo = 0, Page = RomStart * BitsPerByte;
   uint8_t Mode = 0;
   bool Halted = true;

   uint8_t R[Registers] = {};
   int16_t Radius[Stages] = {}, Frequency[Stages] = {}, Delayed[Stages][2] = {};
   int32_t RepeatsLeft = 0, SamplesToPulse = 0;
   int16_t Strength = 0;
   uint8_t PulsePeriod = 0;
   bool Glides = false;
   uint32_t Random = 1;
};
