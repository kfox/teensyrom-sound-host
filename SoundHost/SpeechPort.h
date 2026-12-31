// SPDX-License-Identifier: MIT
//
// Commands and speech data on their way from the bus interrupt to the T6721A in
// loop(), and its end-of-speech pin on the way back. The data goes through the
// module's 40105, a FIFO of 16 nibbles that switching the audio off empties.
#pragma once

#include <atomic>
#include <stdint.h>

#include "T6721a.h"

class SpeechPort
{
public:
   static constexpr uint32_t FifoNibbles = 16;

   // Bus side.

   void reset()
   {
      ArgumentsLeft = 0;
      FifoFloor = FifoHead;
   }

   void writeCommandNibble(uint8_t Nibble)
   {
      if (ArgumentsLeft)
      {
         if (!--ArgumentsLeft) queueCommand(Nibble);
         return;
      }
      Pending = (SpeechCommand)Nibble;
      ArgumentsLeft = argumentsOf(Pending);
      if (Pending == SpeechCommand::AudioOff || Pending == SpeechCommand::PowerDown) FifoFloor = FifoHead;
      if (!ArgumentsLeft) queueCommand(0);
   }

   void writeData(uint8_t Nibble)
   {
      if (!readyForData()) return;
      Fifo[FifoHead % FifoNibbles] = Nibble;
      std::atomic_signal_fence(std::memory_order_release);
      FifoHead = FifoHead + 1;
   }

   bool readyForData() const { return FifoHead - firstWaiting() < FifoNibbles; }
   bool endOfSpeechPin() const { return EndOfSpeechPin; }

   // loop() side.

   template <typename Chip>
   void runCommands(Chip &Speech)
   {
      while (CommandTail != CommandHead)
      {
         std::atomic_signal_fence(std::memory_order_acquire);
         const QueuedCommand &Next = Commands[CommandTail % CommandCapacity];
         Speech.command(Next.Command, Next.Argument);
         std::atomic_signal_fence(std::memory_order_release);
         CommandTail = CommandTail + 1;
      }
   }

   bool takeData(uint8_t &Nibble)
   {
      const uint32_t First = firstWaiting();
      if (First == FifoHead) return false;
      std::atomic_signal_fence(std::memory_order_acquire);
      Nibble = Fifo[First % FifoNibbles];
      std::atomic_signal_fence(std::memory_order_release);
      FifoTail = First + 1;
      return true;
   }

   void setEndOfSpeechPin(bool Level) { EndOfSpeechPin = Level; }

private:
   static constexpr uint32_t CommandCapacity = 64;
   struct QueuedCommand { SpeechCommand Command; uint8_t Argument; };

   static uint8_t argumentsOf(SpeechCommand Command)
   {
      switch (Command)
      {
         case SpeechCommand::LoadAddress: return 5;
         case SpeechCommand::Speed:
         case SpeechCommand::Condition1:
         case SpeechCommand::Condition2: return 1;
         default: return 0;
      }
   }

   void queueCommand(uint8_t Argument)
   {
      if (CommandHead - CommandTail == CommandCapacity) return;
      Commands[CommandHead % CommandCapacity] = {Pending, Argument};
      std::atomic_signal_fence(std::memory_order_release);
      CommandHead = CommandHead + 1;
   }

   // Emptying moves the floor and not the tail, which loop() alone writes.
   uint32_t firstWaiting() const
   {
      const uint32_t Tail = FifoTail, Floor = FifoFloor;
      return (int32_t)(Floor - Tail) > 0 ? Floor : Tail;
   }

   uint8_t Fifo[FifoNibbles] = {};
   volatile uint32_t FifoHead = 0, FifoTail = 0, FifoFloor = 0;

   QueuedCommand Commands[CommandCapacity] = {};
   volatile uint32_t CommandHead = 0, CommandTail = 0;
   SpeechCommand Pending = SpeechCommand::Nop;
   uint8_t ArgumentsLeft = 0;

   volatile bool EndOfSpeechPin = true;
};
