// SPDX-License-Identifier: MIT
//
// Converts a stream from InputHz / InputDivider to OutputHz by a windowed sinc
// interpolated between phases. The ratio is kept as a fraction, so the output
// never drifts from the input's clock.
#pragma once

#include <math.h>
#include <stdint.h>

template <uint32_t InputHz, uint32_t InputDivider, uint32_t OutputHz>
class Resampler
{
public:
   void begin()
   {
      for (uint32_t Phase = 0; Phase <= Phases; Phase++) makeFilter((double)Phase / Phases, Filters[Phase]);
   }

   // Calls Put(int16_t) for each output sample that falls due.
   template <typename Sink>
   void write(int16_t Sample, Sink &&Put)
   {
      Newest = (Newest + 1) % Taps;
      History[Newest] = History[Newest + Taps] = Sample;
      for (; Position < OutputStep; Position += InputStep) Put(interpolate());
      Position -= OutputStep;
   }

private:
   static constexpr uint32_t Taps = 16, Phases = 64;
   static constexpr uint32_t UnityBits = 14, BetweenBits = 10;
   static constexpr int32_t UnityGain = 1 << UnityBits;
   static constexpr double KaiserBeta = 7.0;   // 70 dB down in the stopband
   static constexpr double Pi = 3.14159265358979323846;

   // Position counts in units of 1/OutputStep of an input sample.
   static constexpr uint32_t InputStep = InputHz, OutputStep = OutputHz * InputDivider;
   static_assert(OutputStep <= UINT32_MAX >> BetweenBits && OutputStep <= UINT32_MAX / Phases, "interpolate() is 32-bit");
   static constexpr double Cutoff = OutputStep < InputStep ? (double)OutputStep / InputStep : 1.0;

   static double besselI0(double X)
   {
      double Sum = 1, Term = 1;
      for (int K = 1; K < 30; K++)
      {
         Term *= (X / 2 / K) * (X / 2 / K);
         Sum += Term;
      }
      return Sum;
   }

   static double windowedSinc(double X)
   {
      const double Edge = X / (Taps / 2);
      if (Edge <= -1 || Edge >= 1) return 0;
      const double Window = besselI0(KaiserBeta * sqrt(1 - Edge * Edge)) / besselI0(KaiserBeta);
      const double Angle = Pi * Cutoff * X;
      return Window * (Angle == 0 ? 1 : sin(Angle) / Angle);
   }

   // Every phase sums to exactly UnityGain: a gain that varied with the phase would whistle over a constant level.
   static void makeFilter(double Offset, int16_t (&Filter)[Taps])
   {
      double Ideal[Taps], Sum = 0;
      for (uint32_t Tap = 0; Tap < Taps; Tap++) Sum += Ideal[Tap] = windowedSinc(Tap + 1.0 - Taps / 2 - Offset);

      int32_t Left = UnityGain;
      for (uint32_t Tap = 0; Tap < Taps; Tap++) Left -= Filter[Tap] = (int16_t)lround(Ideal[Tap] / Sum * UnityGain);
      Filter[Offset < 0.5 ? Taps / 2 - 1 : Taps / 2] += Left;
   }

   int16_t interpolate() const
   {
      const uint32_t Scaled = Position * Phases;
      const uint32_t Phase = Scaled / OutputStep;
      const int32_t Between = (int32_t)(((Scaled % OutputStep) << BetweenBits) / OutputStep);
      const int32_t Near = convolve(Filters[Phase]), Far = convolve(Filters[Phase + 1]);
      const int32_t Sum = Near + (int32_t)(((int64_t)(Far - Near) * Between) >> BetweenBits);
      const int32_t Level = (Sum + UnityGain / 2) >> UnityBits;
      return Level > INT16_MAX ? INT16_MAX : Level < INT16_MIN ? INT16_MIN : (int16_t)Level;
   }

   int32_t convolve(const int16_t (&Filter)[Taps]) const
   {
      const int16_t *Oldest = &History[Newest + 1];
      int32_t Sum = 0;
      for (uint32_t Tap = 0; Tap < Taps; Tap++) Sum += Oldest[Tap] * Filter[Tap];
      return Sum;
   }

   int16_t Filters[Phases + 1][Taps];
   int16_t History[2 * Taps] = {};
   uint32_t Newest = 0;
   uint32_t Position = 0;
};
