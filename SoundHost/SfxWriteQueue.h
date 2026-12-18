// SPDX-License-Identifier: MIT
//
// OPL register writes on their way from the bus interrupt to the renderer, one
// producer and one consumer on the same core.
#pragma once

#include <atomic>
#include <stdint.h>

struct SfxWrite
{
   uint32_t Stamp;
   uint8_t Register, Value;
};

class SfxWriteQueue
{
public:
   static constexpr uint32_t Capacity = 2048;

   void push(const SfxWrite &Write)
   {
      const uint32_t Used = Head - Tail;
      if (Used == Capacity)
      {
         Dropped = Dropped + 1;
         return;
      }
      Slots[Head % Capacity] = Write;
      std::atomic_signal_fence(std::memory_order_release);
      Head = Head + 1;
      if (Used >= HighWater) HighWater = Used + 1;
   }

   const SfxWrite *front() const
   {
      if (Head == Tail) return nullptr;
      std::atomic_signal_fence(std::memory_order_acquire);
      return &Slots[Tail % Capacity];
   }

   void pop()
   {
      std::atomic_signal_fence(std::memory_order_release);
      Tail = Tail + 1;
   }

   uint32_t highWater() const { return HighWater; }
   uint32_t dropped() const { return Dropped; }

private:
   SfxWrite Slots[Capacity];
   volatile uint32_t Head = 0, Tail = 0;
   volatile uint32_t HighWater = 0, Dropped = 0;
};
