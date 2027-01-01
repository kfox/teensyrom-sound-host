// SPDX-License-Identifier: MIT
//
// An allophone on its way from the bus interrupt to the SP0256 in loop(), and
// the chip's standby pin on the way back. The chip buffers one allophone.
#pragma once

#include <atomic>
#include <stdint.h>

class AllophonePort
{
public:
   // Bus side.

   // An allophone that comes while another waits is lost.
   void write(uint8_t Allophone)
   {
      if (Written != Taken) return;
      Waiting = Allophone;
      std::atomic_signal_fence(std::memory_order_release);
      Written = Written + 1;
   }

   bool standsBy() const { return ChipStandsBy && Written == Taken; }

   // loop() side.

   bool take(uint8_t &Allophone)
   {
      if (Written == Taken) return false;
      std::atomic_signal_fence(std::memory_order_acquire);
      Allophone = Waiting;
      ChipStandsBy = false;
      std::atomic_signal_fence(std::memory_order_release);
      Taken = Taken + 1;
      return true;
   }

   void setChipStandsBy(bool Level) { ChipStandsBy = Level; }

private:
   volatile uint32_t Written = 0, Taken = 0;
   volatile uint8_t Waiting = 0;
   volatile bool ChipStandsBy = true;
};
