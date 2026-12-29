// SPDX-License-Identifier: MIT
//
// Carries samples from loop() to the USB host interrupt, one writer and one
// reader. The reader starts once TargetSamples are waiting. When it runs dry it
// holds the last sample, because a drop to zero would click, and waits for the
// target again, as it does after dropping a backlog: the reader takes several
// packets at once when a stream starts, which would leave it with no margin.
// After Wes Biggs's teensyrom-snoop (MIT).
#pragma once

#include <atomic>
#include <stdint.h>

class StereoRing
{
public:
   static constexpr uint32_t Capacity = 1024;
   static constexpr uint32_t TargetSamples = 192;   // 4 ms at 48 kHz
   static constexpr uint32_t LimitSamples = 2 * TargetSamples;
   static_assert(LimitSamples < Capacity, "a backlog is dropped before put() laps readPacket()");

   // Laps the oldest samples while nothing reads: readPacket() drops such a backlog whole.
   void put(int16_t Sample)
   {
      const uint32_t Head = this->Head;
      Samples[Head % Capacity] = Sample;
      std::atomic_signal_fence(std::memory_order_release);
      this->Head = Head + 1;
   }

   // Writes 16-bit little-endian stereo with the sample on both sides.
   void readPacket(uint8_t *Packet, uint32_t Frames)
   {
      uint32_t Waiting = Head - Tail;
      std::atomic_signal_fence(std::memory_order_acquire);
      if (Waiting > LimitSamples)   // a backlog is delay that would never go away
      {
         Tail = Tail + Waiting;
         Waiting = 0;
         Playing = false;
      }
      if (Waiting >= TargetSamples) Playing = true;

      for (; Frames; Frames--, Packet += 4)
      {
         if (Playing && Waiting)
         {
            Last = Samples[Tail % Capacity];
            Tail = Tail + 1;
            Waiting--;
         }
         else if (Playing)
         {
            Playing = false;
            Underruns = Underruns + 1;
         }
         Packet[0] = Packet[2] = (uint8_t)Last;
         Packet[1] = Packet[3] = (uint8_t)((uint16_t)Last >> 8);
      }
   }

   uint32_t underruns() const { return Underruns; }

private:
   int16_t Samples[Capacity] = {};
   volatile uint32_t Head = 0, Tail = 0;
   volatile uint32_t Underruns = 0;
   bool Playing = false;
   int16_t Last = 0;
};
