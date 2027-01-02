// SPDX-License-Identifier: MIT
//
// The SP1000's bus interface: parameters on their way from the bus interrupt to
// the chip in loop(), and its busy and timer flags on the way back.
#pragma once

#include <stdint.h>

struct Sp1000Parameters
{
   enum Index : uint8_t { K10 = 0, K1 = 9, ExcitationType, ExcitationAmplitude, Timer1, Timer2, SampleRate, Count = 16 };

   // Nine bits: the data bus, then the address line that serves as the lowest bit of a coefficient.
   int16_t Values[Count] = {};

   uint8_t byte(Index Which) const { return (uint8_t)(Values[Which] >> 1); }
   float coefficient(uint8_t Which) const { return Values[Which] / 256.0f; }
};

class Sp1000Port
{
public:
   // Bus side.

   void writeControl(uint8_t Value)
   {
      Control = Value;
      Written = Written + 1;
   }

   void selectParameter(uint8_t Index) { Selected = Index % Sp1000Parameters::Count; }

   void writeParameter(uint8_t Value, bool LowestBit)
   {
      const uint8_t Index = synthesizes() ? Selected : (Selected + ListeningOffset) % Sp1000Parameters::Count;
      Waiting[Index] = (int8_t)Value * 2 + LowestBit;
      Selected = (Selected + 1) % Sp1000Parameters::Count;
      Written = Written + 1;
   }

   // Once a bus cycle, after any access, for the next one to read.
   void prepareStatus()
   {
      Timer1Shown = Timer1Expiries;
      Timer2Shown = Timer2Expiries;
      Status = (Written != Taken ? Busy : 0) | (Control & Synthesis) |
         (Timer1Shown != Timer1Seen ? Timer1Out : 0) | (Timer2Shown != Timer2Seen ? Timer2Out : 0);
   }

   uint8_t status() const { return Status; }

   void clearTimerFlags()
   {
      Timer1Seen = Timer1Shown;
      Timer2Seen = Timer2Shown;
   }

   // loop() side.

   bool synthesizes() const { return Control & Synthesis; }
   bool timer1LoadsParameters() const { return Control & Timer1Loads; }

   void copyParameters(Sp1000Parameters &Into) const
   {
      for (uint8_t Index = 0; Index < Sp1000Parameters::Count; Index++) Into.Values[Index] = Waiting[Index];
   }

   void takeWrites() { Taken = Written; }
   void timer1Expired() { Timer1Expiries = Timer1Expiries + 1; }
   void timer2Expired() { Timer2Expiries = Timer2Expiries + 1; }

private:
   static constexpr uint8_t Synthesis = 0x40, Timer1Loads = 0x04;
   // A chip that listens has its timers and sample rate at 9 to 11, by the datasheet's table 2.
   static constexpr uint8_t ListeningOffset = Sp1000Parameters::Timer1 - 9;
   static constexpr uint8_t Busy = 0x80, Timer1Out = 0x20, Timer2Out = 0x10;

   volatile int16_t Waiting[Sp1000Parameters::Count] = {};
   volatile uint8_t Control = 0;
   uint8_t Selected = 0;
   volatile uint32_t Written = 0, Taken = 0;
   volatile uint32_t Timer1Expiries = 0, Timer2Expiries = 0;
   uint32_t Timer1Shown = 0, Timer2Shown = 0;
   uint32_t Timer1Seen = 0, Timer2Seen = 0;
   uint8_t Status = 0;
};
