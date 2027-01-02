// SPDX-License-Identifier: MIT
//
// Plays the C64's writes to a DigiMax. The DACs hold each level until the next
// write, which comes at any time, so a 48 kHz sample is the mean of the levels
// that were held during it.
#pragma once

#include <stdint.h>

#include "DigiMax.h"
#include "StereoFrame.h"

class DigiMaxRenderer
{
public:
   static constexpr uint32_t SampleRate = 48000;
   static constexpr uint32_t BlockSamples = 64;

   // StampHz is a whole multiple of SampleRate.
   void begin(uint32_t StampHz, uint32_t Now)
   {
      StampsPerSample = StampHz / SampleRate;
      HeldTo = Now;
   }

   bool blockIsDue(uint32_t Now) const
   {
      return (int32_t)(Now - HeldTo) >= (int32_t)(BlockSamples * StampsPerSample);
   }

   // Queue is the core's WriteSnoop.
   template <typename Queue>
   void renderBlock(Queue &Writes, StereoFrame (&Out)[BlockSamples])
   {
      for (StereoFrame &Frame : Out) Frame = renderSample(Writes);
   }

private:
   // The board's output: 1 uF into 47 kohm, behind two 3.3 kohm resistors in parallel.
   class OutputCapacitor
   {
   public:
      int16_t pass(float Level)
      {
         Charge += (Level - Charge) * ChargePerSample;
         const float Out = (Level - Charge) * Gain;
         return Out > INT16_MAX ? INT16_MAX : Out < INT16_MIN ? INT16_MIN : (int16_t)Out;
      }

   private:
      static constexpr float TimeConstant = 1e-6f * (47000 + 3300 / 2);
      static constexpr float ChargePerSample = 1 / (TimeConstant * SampleRate);
      static constexpr float Gain = 2.0f * INT16_MAX / DigiMax::SideMax;
      float Charge = 0;
   };

   template <typename Queue>
   StereoFrame renderSample(Queue &Writes)
   {
      const uint32_t End = HeldTo + StampsPerSample;
      Left = Right = 0;
      for (const auto *Write = Writes.front(); Write && (int32_t)(End - Write->Stamp) > 0; Write = Writes.front())
      {
         holdTo(Write->Stamp);
         Dacs.write(Write->Address, Write->Data);
         Writes.pop();
      }
      holdTo(End);
      return {LeftOut.pass((float)Left / StampsPerSample), RightOut.pass((float)Right / StampsPerSample)};
   }

   void holdTo(uint32_t Stamp)
   {
      const int32_t Held = (int32_t)(Stamp - HeldTo);
      Left += Dacs.left() * Held;
      Right += Dacs.right() * Held;
      HeldTo = Stamp;
   }

   DigiMax Dacs;
   OutputCapacitor LeftOut, RightOut;
   int32_t Left = 0, Right = 0;   // levels times the stamps they were held for, in this sample
   uint32_t HeldTo = 0, StampsPerSample = 0;
};
