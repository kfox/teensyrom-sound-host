// SPDX-License-Identifier: MIT
//
// The Commodore Magic Voice as the C64 sees it: the 6525 at $DF80-$DFFF, and
// what its outputs do to the ROM and the /GAME, /EXROM and /NMI lines. Nothing
// is plugged into the module's own cartridge port. Runs on the PHI2 path.
#pragma once

#include <stdint.h>

#include "SpeechPort.h"

class MagicVoiceDevice
{
public:
   static constexpr uint32_t RomBytes = 0x4000;

   // Address is the low byte of the $DFxx address, here and below.
   static bool answers(uint8_t Address) { return Address & 0x80; }

   // The C64's reset line.
   void reset()
   {
      PortA = PortB = PortC = DirectionA = DirectionB = DirectionC = Control = 0;
      Latched = 0;
      Raised = false;
      Speech.reset();
      EndOfSpeechWas = Speech.endOfSpeechPin();
      ReadyWas = Speech.readyForData();
   }

   void write(uint8_t Address, uint8_t Value)
   {
      switch (Address & RegisterLines)
      {
         case RegPortA: setPortA(Value, DirectionA); break;
         case RegPortB: setPortB(Value, DirectionB); break;
         case RegPortC:
            PortC = Value;
            if (interruptMode()) Latched &= Value;
            break;
         case RegDirectionA: setPortA(PortA, Value); break;
         case RegDirectionB: setPortB(PortB, Value); break;
         case RegDirectionC: DirectionC = Value; break;   // the interrupt mask in interrupt mode
         case RegControl: Control = Value; break;
      }
      raiseInterrupt();
   }

   uint8_t read(uint8_t Address)
   {
      switch (Address & RegisterLines)
      {
         case RegPortA: return (PortA & DirectionA) | (portAPins() & ~DirectionA);
         case RegPortB: return pinsB();
         case RegPortC: return interruptMode() ? Latched | (Raised ? InterruptPin : 0) | ControlPins : pinsC();
         case RegDirectionA: return DirectionA;
         case RegDirectionB: return DirectionB;
         case RegDirectionC: return DirectionC;
         case RegControl: return Control;
         default: return takeInterrupts();
      }
   }

   // Called on every bus cycle that the module's ROM does not answer.
   void busCycle()
   {
      const bool EndOfSpeech = Speech.endOfSpeechPin(), Ready = Speech.readyForData();
      if (EndOfSpeech == EndOfSpeechWas && Ready == ReadyWas) return;

      if (EndOfSpeechWas && !EndOfSpeech) Latched |= InterruptEndOfSpeech;
      if (Ready != ReadyWas && Ready == (bool)(Control & ControlRisingReady)) Latched |= InterruptReady;
      EndOfSpeechWas = EndOfSpeech;
      ReadyWas = Ready;
      raiseInterrupt();
   }

   bool nmiIsLow() const { return Raised; }

   // The gate array, with no cartridge in the module. Its ROM shows where /GAME makes the C64 leave the bus free.
   bool gameIsLow() const { return controlOutput(ControlCA, ControlCAManual, LineCA) && (pinsB() & RomSelect); }
   bool exromIsLow() const { return !controlOutput(ControlCB, ControlCBManual, LineCB); }

   static bool romAnswers(uint16_t Address) { return (Address & 0xA000) == 0xA000; }

   // $A000-$BFFF is the ROM's first half and $E000-$FFFF its second.
   static uint32_t romOffset(uint16_t Address) { return (Address & 0x1FFF) | (Address & 0x4000) >> 1; }

   SpeechPort Speech;

private:
   static constexpr uint8_t RegisterLines = 0x07;
   enum : uint8_t { RegPortA, RegPortB, RegPortC, RegDirectionA, RegDirectionB, RegDirectionC, RegControl };

   static constexpr uint8_t FifoShiftIn = 0x10;                          // port A, out
   static constexpr uint8_t PinGame = 0x20, PinEndOfSpeech = 0x40, PinReady = 0x80;   // port A, in
   static constexpr uint8_t CommandWrite = 0x10, RomSelect = 0x40;       // port B, out
   static constexpr uint8_t NibbleMask = 0x0F;

   static constexpr uint8_t InterruptEndOfSpeech = 0x04, InterruptReady = 0x08, InterruptSources = 0x1F;
   static constexpr uint8_t InterruptPin = 0x20, ControlPins = 0xC0;     // port C in interrupt mode

   static constexpr uint8_t ControlInterrupts = 0x01, ControlRisingReady = 0x04;
   static constexpr uint8_t ControlCA = 0x10, ControlCAManual = 0x20, ControlCB = 0x40, ControlCBManual = 0x80;
   static constexpr uint8_t LineCA = 0x40, LineCB = 0x80;                // port C otherwise

   bool interruptMode() const { return Control & ControlInterrupts; }

   // A pin that is an input reads high: the module pulls its lines up.
   uint8_t pinsB() const { return PortB | (uint8_t)~DirectionB; }
   uint8_t pinsC() const { return PortC | (uint8_t)~DirectionC; }

   uint8_t portAPins() const
   {
      return NibbleMask | FifoShiftIn | PinGame | (EndOfSpeechWas ? PinEndOfSpeech : 0) | (ReadyWas ? PinReady : 0);
   }

   bool controlOutput(uint8_t Level, uint8_t Manual, uint8_t Line) const
   {
      if (!interruptMode()) return pinsC() & Line;
      return !(Control & Manual) || (Control & Level);
   }

   void setPortA(uint8_t Value, uint8_t Direction)
   {
      const uint8_t Was = PortA | (uint8_t)~DirectionA, Pins = Value | (uint8_t)~Direction;
      PortA = Value;
      DirectionA = Direction;
      if (Pins & ~Was & FifoShiftIn) Speech.writeData(Pins & NibbleMask);
   }

   void setPortB(uint8_t Value, uint8_t Direction)
   {
      const uint8_t Was = pinsB();
      PortB = Value;
      DirectionB = Direction;
      if (pinsB() & ~Was & CommandWrite) Speech.writeCommandNibble(pinsB() & NibbleMask);
   }

   void raiseInterrupt()
   {
      if (interruptMode() && (Latched & DirectionC & InterruptSources)) Raised = true;
   }

   // The module's software masks everything before it reads which interrupts came in, so the mask does not
   // hide them here.
   uint8_t takeInterrupts()
   {
      const uint8_t Taken = Latched;
      Latched = 0;
      Raised = false;
      return Taken;
   }

   uint8_t PortA = 0, PortB = 0, PortC = 0, DirectionA = 0, DirectionB = 0, DirectionC = 0, Control = 0;
   uint8_t Latched = 0;
   bool Raised = false;
   bool EndOfSpeechWas = true, ReadyWas = true;
};
