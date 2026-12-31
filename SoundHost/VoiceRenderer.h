// SPDX-License-Identifier: MIT
//
// Runs the Magic Voice's T6721A in step with the CPU clock, one sample at a time
// because the C64 waits for it to take its data, and converts it to 48 kHz.
#pragma once

#include <math.h>
#include <stdint.h>

#include "Resampler.h"
#include "SpeechPort.h"
#include "T6721a.h"

class VoiceRenderer
{
public:
   static constexpr uint32_t OutputHz = 48000;

   // StampHz is a whole multiple of the chip's sample rate.
   void begin(uint32_t StampHz, uint32_t Now)
   {
      StampsPerSample = StampHz / T6721a::SampleRate;
      SampleAt = Now;
      Converter.begin();
   }

   void reset() { Chip.reset(); }

   bool sampleIsDue(uint32_t Now) const { return (int32_t)(Now - SampleAt) >= (int32_t)StampsPerSample; }

   // Calls Put(int16_t) for each output sample that falls due.
   template <typename Sink>
   void renderSample(SpeechPort &Port, Sink &&Put)
   {
      Port.runCommands(Chip);
      const int32_t Level = Chip.sample([&Port](uint8_t &Nibble) { return Port.takeData(Nibble); });
      Port.setEndOfSpeechPin(Chip.endOfSpeechPin());
      SampleAt += StampsPerSample;
      Converter.write((int16_t)(Level * FullScale), [&](int16_t Sample) { Put(lowPass(Sample)); });
   }

private:
   static constexpr int32_t FullScale = 2;   // the chip's 15 bits to 16
   static constexpr float FilterShare = 0.2639f;   // the module's audio output: 10 kOhm and 6.8 nF, at 48 kHz

   int16_t lowPass(int16_t Sample)
   {
      Filtered += FilterShare * (Sample - Filtered);
      return (int16_t)lroundf(Filtered);
   }

   T6721a Chip;
   Resampler<T6721a::ClockHz, T6721a::ClocksPerSample, OutputHz> Converter;
   uint32_t SampleAt = 0, StampsPerSample = 0;
   float Filtered = 0;
};
