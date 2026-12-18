// SPDX-License-Identifier: MIT
//
// The YM3526's two timers and its status register, kept current on the bus side
// so that a status read only copies a byte. The audio core runs its own copy of
// the timers, for CSM, at the time of the samples it renders.
#pragma once

#include <stdint.h>

class OplTimers
{
public:
   static constexpr uint32_t MasterClockHz = 3579545;

   void begin(uint32_t StampHz)
   {
      *this = OplTimers();
      Timer1.TickStamps = stampsPer(MasterClocksPerTick1, StampHz);
      Timer2.TickStamps = stampsPer(MasterClocksPerTick2, StampHz);
   }

   void write(uint8_t Register, uint8_t Value, uint32_t Now)
   {
      if (Register == RegTimer1) Timer1.Preset = Value;
      else if (Register == RegTimer2) Timer2.Preset = Value;
      else if (Register == RegControl) control(Value, Now);
   }

   // Called on every bus cycle, so stamps that wrap are never compared across more than one timer period.
   void advance(uint32_t Now)
   {
      if (!AnyRunning || !reached(NextDue, Now)) return;
      expire(Timer1, FlagTimer1, Now);
      expire(Timer2, FlagTimer2, Now);
      refresh();
   }

   uint8_t status() const { return Status; }

private:
   static constexpr uint32_t MasterClocksPerTick1 = 288, MasterClocksPerTick2 = 1152;
   static constexpr uint32_t TicksToOverflow = 256;
   static constexpr uint8_t RegTimer1 = 0x02, RegTimer2 = 0x03, RegControl = 0x04;
   static constexpr uint8_t ControlReset = 0x80, ControlStart1 = 0x01, ControlStart2 = 0x02;
   static constexpr uint8_t FlagIrq = 0x80, FlagTimer1 = 0x40, FlagTimer2 = 0x20;
   static constexpr uint8_t AlwaysHigh = 0x06;   // a real YM3526 reads so, per VICE's fmopl.c

   struct Timer
   {
      uint32_t TickStamps = 0, Due = 0;
      uint8_t Preset = 0;
      bool Running = false;

      uint32_t period() const { return (TicksToOverflow - Preset) * TickStamps; }
   };

   static uint32_t stampsPer(uint32_t MasterClocks, uint32_t StampHz)
   {
      return (uint32_t)(((uint64_t)MasterClocks * StampHz + MasterClockHz / 2) / MasterClockHz);
   }

   static bool reached(uint32_t Due, uint32_t Now) { return (int32_t)(Now - Due) >= 0; }

   static bool earlier(const Timer &A, const Timer &B) { return (int32_t)(A.Due - B.Due) < 0; }

   void control(uint8_t Value, uint32_t Now)
   {
      if (Value & ControlReset) Flags = 0;
      else
      {
         const uint8_t Masked = Value & (FlagTimer1 | FlagTimer2);
         Flags &= ~Masked;
         Unmasked = ~Masked;
         start(Timer1, Value & ControlStart1, Now);
         start(Timer2, Value & ControlStart2, Now);
      }
      refresh();
   }

   static void start(Timer &T, bool Run, uint32_t Now)
   {
      T.Running = Run;
      T.Due = Now + T.period();
   }

   void expire(Timer &T, uint8_t Flag, uint32_t Now)
   {
      if (!T.Running || !reached(T.Due, Now)) return;
      Flags |= Flag;
      T.Due += T.period();
   }

   void refresh()
   {
      const uint8_t Visible = Flags & Unmasked;
      Status = Visible | (Visible ? FlagIrq : 0) | AlwaysHigh;

      AnyRunning = Timer1.Running || Timer2.Running;
      const bool Timer1Next = !Timer2.Running || (Timer1.Running && earlier(Timer1, Timer2));
      NextDue = Timer1Next ? Timer1.Due : Timer2.Due;
   }

   Timer Timer1, Timer2;
   uint32_t NextDue = 0;
   bool AnyRunning = false;
   uint8_t Flags = 0, Unmasked = FlagTimer1 | FlagTimer2;
   uint8_t Status = AlwaysHigh;
};
