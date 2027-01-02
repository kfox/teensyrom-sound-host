// SPDX-License-Identifier: MIT
//
// The speaking half of the General Instrument SP1000: an excitation, pulses or
// noise, through a lattice filter of ten stages. Written from its datasheet,
// printed in the manual of the Lis'ner 1000.
//
// The datasheet does not give the excitations. The first pulse and the level of
// the noise are fitted to a recording of a Hearsay 1000. The other four pulses are
// read off oscilloscope drawings, figure 6-1 of a Technische Universiteit Eindhoven
// thesis, https://pure.tue.nl/ws/portalfiles/portal/46738541/296078-1.pdf, which
// also has the amplitude scale and the overflow.
#pragma once

#include <math.h>
#include <stdint.h>

#include "Sp1000Port.h"

class Sp1000
{
public:
   uint32_t clocksPerSample(const Sp1000Port &Port) const
   {
      const uint32_t DeadClocks = Active.byte(Sp1000Parameters::SampleRate) & 0x3F;
      return (Port.synthesizes() ? SynthesisStages : RecognitionStages) * (ClocksPerStage + DeadClocks);
   }

   // -1 to 1, in the 256 steps of the chip's converter.
   float sample(Sp1000Port &Port)
   {
      Port.takeWrites();
      runTimers(Port);
      if (!Port.synthesizes()) return 0;

      const uint8_t Gain = Active.byte(Sp1000Parameters::ExcitationType) & 7;
      const int32_t Speech = lrintf(filter(excitation()) * OutputUnit);
      return (int8_t)(Speech >> (HighestGain - Gain)) / 128.0f;   // too loud wraps around, as on the chip
   }

private:
   static constexpr uint32_t SynthesisStages = 10, RecognitionStages = 8, ClocksPerStage = 28;

   // The filter's output is a 16-bit word, and the gain picks the eight bits of it that are heard.
   static constexpr float OutputUnit = 256, FilterLimit = 32767 / OutputUnit;
   static constexpr uint8_t HighestGain = 7;

   static constexpr float NoiseLevel = 0.44f;

   struct Pulse { uint8_t Length; int8_t Percent[49]; };
   static constexpr Pulse Pulses[5] =
   {
      {32, {72, -26, 6, -20, 18, -20, 14, -23, 7, -9, 0, 0, 2, 2, -9, 2, -8, 6, -5, 2, -5, 5, -8, 6, -9, 4, -6, 3, -5, 1, -2, 2}},
      {36, {0, 0, 2, 3, 7, 9, 14, 19, 24, 33, 40, 48, 58, 64, 72, 77, 82, 89, 92, 94, 96, 97, 97, 96, 91, 76, 60, 39, 22, 17, 11,
         9, 7, 5, 3, 2}},
      {47, {0, 0, 0, 2, 2, 3, 4, 5, 8, 9, 12, 15, 18, 21, 25, 29, 36, 41, 45, 53, 60, 67, 76, 81, 86, 89, 91, 93, 92, 92, 91, 88,
         81, 74, 69, 59, 51, 42, 32, 26, 20, 17, 13, 9, 6, 4, 2}},
      {30, {1, 2, 3, 4, 7, 10, 19, 26, 36, 50, 60, 71, 81, 85, 84, 83, 82, 68, 43, 26, -6, -22, -40, -39, -35, -24, -18, -12, -6, -4}},
      {49, {2, 2, 2, 2, 2, 2, 3, 4, 5, 8, 11, 15, 22, 25, 30, 37, 42, 50, 56, 63, 73, 78, 82, 87, 90, 94, 95, 95, 93, 89, 86, 80,
         76, 65, 59, 52, 43, 36, 30, 22, 18, 13, 11, 8, 5, 3, 3, 2, 2}},
   };

   // A timer counts its parameter down to 0, and so takes a sample more than that.
   void runTimers(Sp1000Port &Port)
   {
      const bool Expired1 = Left1 == 0, Expired2 = Left2 == 0;
      if (Port.timer1LoadsParameters() ? Expired1 : Expired2) Port.copyParameters(Active);

      if (Expired1)
      {
         Left1 = Active.byte(Sp1000Parameters::Timer1);
         SincePulse = 0;
         Port.timer1Expired();
      }
      else
      {
         Left1--;
         SincePulse++;
      }

      if (Expired2)
      {
         Left2 = Active.byte(Sp1000Parameters::Timer2);
         Port.timer2Expired();
      }
      else Left2--;
   }

   float excitation()
   {
      const uint8_t Amplitude = Active.byte(Sp1000Parameters::ExcitationAmplitude);
      const float Magnitude = ldexpf(1 + (Amplitude & 7) / 8.0f, (Amplitude >> 3 & 15) - 14);
      const float Level = Amplitude & 0x80 ? -Magnitude : Magnitude;
      const uint8_t Type = Active.byte(Sp1000Parameters::ExcitationType) >> 4 & 7;
      switch (Type)
      {
         case 0: return 0;
         case 1: return Level;
         case 2: return noiseIsHigh() ? NoiseLevel * Level : -NoiseLevel * Level;
         default:
         {
            const Pulse &Shape = Pulses[Type - 3];
            return SincePulse < Shape.Length ? Shape.Percent[SincePulse] / 100.0f * Level : 0;
         }
      }
   }

   bool noiseIsHigh()
   {
      Noise = Noise >> 1 ^ (Noise & 1 ? 0xB400 : 0);
      return Noise & 1;
   }

   float filter(float Forward)
   {
      for (uint32_t Stage = Stages; Stage-- > 0;)
      {
         const float Reflection = Active.coefficient(Sp1000Parameters::K1 - Stage);
         Forward = limited(Forward - Reflection * Backward[Stage]);
         Backward[Stage + 1] = Backward[Stage] + Reflection * Forward;
      }
      Backward[0] = Forward;
      return Forward;
   }

   static float limited(float Value) { return fmaxf(-FilterLimit, fminf(FilterLimit, Value)); }

   static constexpr uint32_t Stages = Sp1000Parameters::K1 + 1;

   Sp1000Parameters Active;
   uint8_t Left1 = 0, Left2 = 0, SincePulse = 0;
   uint16_t Noise = 1;
   float Backward[Stages + 1] = {};
};
