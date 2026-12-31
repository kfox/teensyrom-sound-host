// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Copyright (c) 2026 Kelly Fox
//
// The Toshiba T6721A speech synthesizer of the Magic Voice: ten-stage PARCOR
// speech in 96-bit and 48-bit frames. Ported from MAME's t6721a.cpp, with its
// timers folded into the 8 kHz sample clock, see LICENSE.t6721a.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum class SpeechCommand : uint8_t
{
   Nop, Start, Stop, LoadAddress, AudioOn, Speed, Condition1, Condition2, ReadRom, PowerDown, AudioOff, PowerUp
};

class T6721a
{
public:
   static constexpr uint32_t ClockHz = 640000, ClocksPerSample = 80;
   static constexpr uint32_t SampleRate = ClockHz / ClocksPerSample;

   void reset() { *this = T6721a(); }

   // Low while the frame after the end of a word lasts.
   bool endOfSpeechPin() const { return !EndSamplesLeft; }

   void command(SpeechCommand Command, uint8_t Argument)
   {
      if (PoweredDown && Command != SpeechCommand::PowerUp) return;
      switch (Command)
      {
         case SpeechCommand::Start: if (!Speaking) start(); break;
         case SpeechCommand::Stop: stop(); break;
         case SpeechCommand::AudioOn: Audible = true; break;
         case SpeechCommand::AudioOff: Audible = false; break;
         case SpeechCommand::Speed: if (!Speaking) Speed = Argument; break;
         case SpeechCommand::Condition1: if (!Speaking) Condition1 = Argument; break;
         case SpeechCommand::Condition2: if (!Speaking) Condition2 = Argument; break;
         case SpeechCommand::PowerDown: reset(); PoweredDown = true; break;
         case SpeechCommand::PowerUp: PoweredDown = false; break;
         default: break;
      }
   }

   // One output sample, +-16384. NextNibble(uint8_t &) gives the next four bits of speech data, or
   // false when there are none yet: a frame then waits, where the real chip would read garbage.
   template <typename Source>
   int16_t sample(Source &&NextNibble)
   {
      if (EndSamplesLeft) EndSamplesLeft--;
      if (Speaking)
      {
         if (!FrameSamplesLeft--) beginFrame();
         if (Loading) load(NextNibble);
      }
      const int32_t Level = Speaking ? synthesize() : 0;
      return Audible ? (int16_t)(Level & ~DacUnusedBits) : 0;
   }

private:
   static constexpr uint32_t Parameters = 12, Energy = 0, Pitch = 1, FirstCoefficient = 2, Coefficients = 10;
   static constexpr uint32_t UnvoicedParameters = 6, Parameters48 = 10;
   static constexpr uint32_t InterpolationSteps = 8;
   static constexpr uint32_t EndEnergy48 = 63;
   static constexpr int32_t SilentPitch96 = 126;
   static constexpr int32_t SourceLevel = 4096, PulseLevel = 6523;
   static constexpr int32_t LevelMin = -16384, LevelMax = 16383, DacUnusedBits = 63;
   static constexpr uint8_t Condition1Loss = 0x04, Condition1Triangle = 0x08;
   static constexpr uint8_t Condition2EightStages = 0x01, Condition2ShortFrame = 0x04, Condition2Frame96 = 0x08;

   static constexpr uint8_t Widths96[Parameters] = {7, 7, 10, 10, 10, 8, 8, 8, 7, 7, 7, 7};
   static constexpr uint8_t Widths48[Parameters] = {6, 6, 7, 5, 5, 4, 4, 4, 4, 3, 0, 0};
   static constexpr uint8_t SpeedPercent[16] = {100, 70, 80, 90, 100, 110, 120, 130, 140, 150, 155, 100, 100, 100, 100, 100};

   // MAME estimated the 48-bit tables from the module's 96-bit vocabulary.
   static constexpr uint8_t Energy48[64] = {
      0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2,
      2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5, 6, 8, 8, 8,
      10, 10, 12, 12, 13, 14, 16, 17, 19, 22, 24, 28, 30, 36, 41, 43,
      46, 51, 57, 64, 67, 71, 79, 88, 97, 108, 120, 126, 126, 126, 126, 127
   };
   static constexpr uint8_t Pitch48[64] = {
      0, 21, 22, 22, 24, 26, 27, 28, 28, 29, 29, 30, 31, 32, 33, 34,
      34, 35, 36, 37, 38, 39, 40, 41, 43, 44, 45, 46, 47, 48, 49, 49,
      50, 51, 52, 52, 53, 54, 55, 56, 56, 57, 58, 58, 59, 59, 60, 60,
      60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75
   };
   static constexpr int16_t Coefficients48[264] = {
      8064, 4152, 2648, 2264, 1736, 1136, 464, 128, 128, 96, 32, -448, -1344, -1928, -2200, -2360,
      -2536, -2816, -2984, -3064, -3248, -3744, -4304, -4512, -4512, -4776, -5344, -5688, -5760, -5904, -6256, -6656,
      -6872, -7072, -7336, -7664, -8072, -8360, -8656, -9008, -9232, -9432, -9608, -9728, -9912, -10168, -10448, -10768,
      -11168, -11544, -11808, -12072, -12328, -12536, -12752, -13016, -13400, -13784, -14000, -14136, -14336, -14608, -14840, -14968,
      -15024, -15072, -15120, -15200, -15328, -15416, -15464, -15488, -15496, -15512, -15520, -15520, -15520, -15520, -15520, -15560,
      -15648, -15704, -15728, -15760, -15776, -15784, -15800, -15816, -15832, -15840, -15856, -15904, -15952, -15968, -15968, -15984,
      -16016, -16032, -16032, -16032, -16032, -16032, -16040, -16056, -16064, -16064, -16064, -16072, -16088, -16128, -16192, -16224,
      -16225, -16230, -16236, -16241, -16247, -16253, -16259, -16265, -16271, -16276, -16282, -16288, -16294, -16300, -16305, -16311,
      15104, 14960, 14672, 14448, 14224, 13872, 13400, 12904, 12376, 11824, 11320, 10544, 9448, 8544, 7792, 6696,
      5424, 4576, 3968, 2992, 1616, 200, -992, -2040, -3176, -4640, -6264, -7392, -7960, -8608, -9320, -9664,
      9696, 7512, 6384, 6088, 5832, 5152, 4248, 3496, 2760, 1976, 1320, 872, 480, 80, -408, -1080,
      -1832, -2712, -3640, -4512, -5312, -6016, -6832, -7760, -8600, -9336, -9984, -10720, -11416, -11816, -12024, -12096,
      -8448, -7232, -6016, -4512, -3136, -1920, -608, 768, 2016, 3200, 4736, 6208, 7200, 8064, 8928, 9856,
      8704, 6304, 4896, 3808, 2784, 1920, 928, 32, -704, -1504, -2496, -3680, -4832, -6208, -8064, -10112,
      9600, 9152, 8192, 7200, 6368, 5504, 4672, 3616, 2144, 928, 352, 64, -256, -960, -2048, -2944,
      6144, 2688, 1024, 320, -320, -1088, -1920, -2496, -2944, -3456, -3968, -4608, -5184, -5376, -5376, -5376,
      -5120, -4800, -3968, -2816, -1408, -64, 1472, 3840
   };
   static constexpr uint16_t CoefficientOffsets48[8] = {0, 128, 160, 192, 208, 224, 240, 256};

   bool frame96() const { return Condition2 & Condition2Frame96; }

   uint32_t frameSamples() const
   {
      return (Condition2 & Condition2ShortFrame ? 80 : 160) * SpeedPercent[Speed] / 100;
   }

   void start()
   {
      stop();
      Speaking = FirstFrame = true;
      BitsLeft = 0;
      EndSamplesLeft = 0;
      InterpolationSamples = FrameSamplesLeft = frameSamples();
   }

   void stop()
   {
      Speaking = Loading = false;
      SamplesIntoFrame = 0;
      PitchCount = 0;
      memset(Glottal, 0, sizeof Glottal);
      memset(Previous, 0, sizeof Previous);
      memset(Target, 0, sizeof Target);
      memset(Delay, 0, sizeof Delay);
   }

   void beginFrame()
   {
      FrameSamplesLeft = frameSamples() - 1;
      if (Loading) return;
      Loading = AllOnes = true;
      Parameter = ParameterBits = 0;
      SkipBit = FirstFrame && !frame96();
      FirstFrame = false;
      memset(Raw, 0, sizeof Raw);
   }

   // The chip takes a nibble in 80 clocks, which is one sample.
   template <typename Source>
   void load(Source &&NextNibble)
   {
      if (!BitsLeft)
      {
         if (!NextNibble(Nibble)) return;
         BitsLeft = 4;
      }
      while (Loading && BitsLeft)
      {
         const bool Bit = Nibble & 1;
         Nibble >>= 1;
         BitsLeft--;
         if (SkipBit) SkipBit = false;
         else accept(Bit);
      }
   }

   void accept(bool Bit)
   {
      AllOnes = AllOnes && Bit;
      if (frame96() && Parameter == Pitch && !ParameterBits && !Raw[Energy])
      {
         if (Bit) endSpeech();
         else beSilent();
         return;
      }

      Raw[Parameter] |= Bit << ParameterBits;
      if (++ParameterBits < (frame96() ? Widths96 : Widths48)[Parameter]) return;
      ParameterBits = 0;
      Parameter++;
      if (!frame96() && Parameter == 1 && !Raw[Energy]) beSilent();
      else if (!frame96() && Parameter == 1 && Raw[Energy] == EndEnergy48) endSpeech();
      else if (Parameter == parametersInFrame()) finishFrame();
   }

   uint32_t parametersInFrame() const
   {
      if (Parameter > Pitch && !Raw[Pitch]) return UnvoicedParameters;
      return frame96() ? Parameters : Parameters48;
   }

   void beSilent()
   {
      Loading = false;
      memcpy(Previous, Target, sizeof Previous);
      Target[Energy] = 0;
      SamplesIntoFrame = 0;
   }

   void endSpeech()
   {
      stop();
      EndSamplesLeft = frameSamples();
   }

   void finishFrame()
   {
      Loading = false;
      if (AllOnes)
      {
         stop();
         return;
      }
      memcpy(Previous, Target, sizeof Previous);
      Target[Energy] = frame96() ? Raw[Energy] : Energy48[Raw[Energy]];
      Target[Pitch] = frame96() ? Raw[Pitch] : Pitch48[Raw[Pitch]];
      for (uint32_t Num = FirstCoefficient; Num < Parameters; Num++) Target[Num] = Num < Parameter ? coefficient(Num) : 0;
      if (Target[Energy] == 1 && Target[Pitch] == SilentPitch96) Target[Energy] = 0;
      SamplesIntoFrame = 0;
      InterpolationSamples = frameSamples();
   }

   int32_t coefficient(uint32_t Num) const
   {
      if (!frame96()) return Coefficients48[CoefficientOffsets48[Num - FirstCoefficient] + Raw[Num]];
      const int32_t SignBit = 1 << (Widths96[Num] - 1);
      return ((Raw[Num] ^ SignBit) - SignBit) * (1 << (15 - Widths96[Num]));
   }

   int32_t synthesize()
   {
      const int32_t Step = SamplesIntoFrame * InterpolationSteps / InterpolationSamples;
      int32_t Values[Parameters];
      for (uint32_t Num = 0; Num < Parameters; Num++)
         Values[Num] = (Previous[Num] * ((int32_t)InterpolationSteps - Step) + Target[Num] * Step) / (int32_t)InterpolationSteps;
      if (SamplesIntoFrame < InterpolationSamples) SamplesIntoFrame++;
      return lattice(excitation(Values[Pitch]) * Values[Energy] / 127, &Values[FirstCoefficient]);
   }

   int32_t excitation(int32_t Period)
   {
      Noise = (Noise >> 1) | (((Noise ^ (Noise >> 1)) & 1) << 14);
      if (!Target[Pitch]) return Noise & 1 ? SourceLevel : -SourceLevel;

      if (Period < 1) Period = 1;
      PitchCount = (PitchCount + 1) % Period;
      if (Condition1 & Condition1Triangle) return SourceLevel - abs((int32_t)PitchCount * 4 * SourceLevel / Period - 2 * SourceLevel);

      const int32_t Pulse = (PitchCount ? 0 : PulseLevel) + (Glottal[0] * 778 - Glottal[1] * 148) / 1024;
      Glottal[1] = Glottal[0];
      Glottal[0] = Pulse;
      return Pulse;
   }

   int32_t lattice(int32_t Level, const int32_t *K)
   {
      const int32_t Stages = Condition2 & Condition2EightStages ? 8 : Coefficients;
      for (int32_t Stage = Stages - 1; Stage >= 0; Stage--)
      {
         Level -= (int32_t)((int64_t)K[Stage] * Delay[Stage] / 16384);
         Level = Level < LevelMin ? LevelMin : Level > LevelMax ? LevelMax : Level;
         if (Stage + 1 < Stages) Delay[Stage + 1] = Delay[Stage] + (int32_t)((int64_t)K[Stage] * Level / 16384);
      }
      Delay[0] = Level;
      if (Condition1 & Condition1Loss)
         for (int32_t &Stored : Delay) Stored -= Stored / 256;
      return Level;
   }

   bool PoweredDown = false, Audible = false, Speaking = false;
   uint8_t Speed = 0, Condition1 = 0, Condition2 = 0;

   bool Loading = false, FirstFrame = false, SkipBit = false, AllOnes = false;
   uint8_t Nibble = 0, BitsLeft = 0;
   uint32_t Parameter = 0, ParameterBits = 0;
   uint16_t Raw[Parameters] = {};

   uint32_t FrameSamplesLeft = 0, EndSamplesLeft = 0;
   uint32_t SamplesIntoFrame = 0, InterpolationSamples = 160;
   uint32_t PitchCount = 0;
   uint32_t Noise = 1;
   int32_t Glottal[2] = {};
   int32_t Previous[Parameters] = {}, Target[Parameters] = {};
   int32_t Delay[Coefficients] = {};
};
