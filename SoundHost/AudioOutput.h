// SPDX-License-Identifier: MIT
//
// Everything between a renderer's samples and the USB audio device.
#pragma once

#include "Resampler.h"
#include "SfxRenderer.h"
#include "StereoRing.h"

class AudioOutput
{
public:
   static constexpr uint32_t OutputHz = 48000;

   void begin() { Converter.begin(); }

   template <uint32_t Count>
   void write(const int16_t (&Block)[Count])
   {
      for (const int16_t Sample : Block) Converter.write(Sample, [this](int16_t Out) { Ring.put(Out); });
   }

   StereoRing Ring;

private:
   Resampler<OplTimers::MasterClockHz, SfxRenderer::MasterClocksPerSample, OutputHz> Converter;
};
