// SPDX-License-Identifier: MIT
//
// Plays MIDI on the OPL's nine voices, by the same register writes that a C64 program makes.
#pragma once

#include <math.h>
#include <stdint.h>

#include "FmPatches.h"
#include "OplTimers.h"
#include "SfxWriteQueue.h"

class FmSynth
{
public:
   static constexpr uint8_t VoiceCount = 9, PercussionChannel = 10;

   explicit FmSynth(SfxWriteQueue &Writes) : Writes(Writes) {}

   void begin(uint32_t At)
   {
      Now = At;
      write(WaveSelect, WaveSelectOn);
      for (Part &P : Parts) P = {};
   }

   // The next messages' writes take this stamp.
   void setNow(uint32_t At) { Now = At; }

   void strike(uint8_t Note, uint8_t Velocity, uint8_t Channel)
   {
      const FmDrum *Drum = Channel == PercussionChannel ? drumFor(Note) : nullptr;
      if (Channel == PercussionChannel && !Drum) return;
      const uint8_t V = voiceFor(Note, Channel);
      if (Voices[V].KeyOn) keyOff(V);
      Voices[V] = {Note, Drum ? Drum->PlayedAt : Note, Velocity, Channel, true, ++Strikes,
         Drum ? &Drum->Patch : &FmFamilies[partOf(Channel).Program / ProgramsPerFamily]};
      setPatch(V);
      setPitch(V);
   }

   void release(uint8_t Note, uint8_t Channel)
   {
      for (uint8_t V = 0; V < VoiceCount; V++)
         if (plays(V, Note, Channel)) keyOff(V);
   }

   // The messages that change how a channel sounds. Type and Channel are as in MidiNotes.
   void adjust(uint8_t Type, uint8_t Channel, uint8_t Data1, uint8_t Data2)
   {
      Part &P = partOf(Channel);
      if (Type == ProgramChange) P.Program = Data1 & 0x7F;
      else if (Type == PitchBend) setBend(Channel, ((Data2 & 0x7F) << 7 | (Data1 & 0x7F)) - BendCentre);
      else if (Type == ControlChange && Data1 == ChannelVolume) setVolume(Channel, Data2 & 0x7F);
      else if (Type == ControlChange && Data1 == ResetControllers) setBend(Channel, 0);
   }

   // An unplugged controller sends nothing when its wheel springs back.
   void centreBends()
   {
      for (uint8_t Channel = 1; Channel <= ChannelCount; Channel++) setBend(Channel, 0);
   }

private:
   static constexpr uint8_t ChannelCount = 16;
   static constexpr uint8_t ControlChange = 0xB0, ProgramChange = 0xC0, PitchBend = 0xE0;
   static constexpr uint8_t ChannelVolume = 7, ResetControllers = 121;
   static constexpr int16_t BendCentre = 0x2000;
   static constexpr float BendSemitones = 2;
   static constexpr uint8_t WaveSelect = 0x01, WaveSelectOn = 0x20;
   static constexpr uint8_t Additive = 0x01, KeyOnBit = 0x20;
   static constexpr uint8_t LevelBits = 0x3F, CarrierOffset = 3;
   static constexpr float StepsPerDecade = 20 / 0.75f;   // the chip's levels are 0.75 dB apart
   static constexpr float SampleHz = OplTimers::MasterClockHz / 72.0f;

   struct Part
   {
      uint8_t Program = 0, Volume = 127;
      int16_t Bend = 0;
   };

   struct Voice
   {
      uint8_t Note, PlayedAt, Velocity, Channel;   // the channel is 0 until the first strike
      bool KeyOn;
      uint32_t Strike;
      const FmPatch *Patch;
   };

   static const FmDrum *drumFor(uint8_t Note)
   {
      for (const FmDrum &Drum : FmDrums)
         if (Drum.Note == Note) return &Drum;
      return nullptr;
   }

   Part &partOf(uint8_t Channel) { return Parts[Channel - 1]; }

   bool plays(uint8_t V, uint8_t Note, uint8_t Channel) const
   {
      return Voices[V].Note == Note && Voices[V].Channel == Channel;
   }

   // The voice that already plays the note, or the oldest that is released, or the oldest.
   uint8_t voiceFor(uint8_t Note, uint8_t Channel) const
   {
      uint8_t Best = 0;
      for (uint8_t V = 0; V < VoiceCount; V++)
      {
         if (plays(V, Note, Channel)) return V;
         const bool Freer = Voices[Best].KeyOn && !Voices[V].KeyOn;
         const bool Older = Voices[Best].KeyOn == Voices[V].KeyOn && Voices[V].Strike < Voices[Best].Strike;
         if (Freer || Older) Best = V;
      }
      return Best;
   }

   void setBend(uint8_t Channel, int16_t Bend)
   {
      partOf(Channel).Bend = Bend;
      for (uint8_t V = 0; V < VoiceCount; V++)
         if (Voices[V].Channel == Channel) setPitch(V);
   }

   void setVolume(uint8_t Channel, uint8_t Volume)
   {
      partOf(Channel).Volume = Volume;
      for (uint8_t V = 0; V < VoiceCount; V++)
         if (Voices[V].Channel == Channel) setLevels(V);
   }

   void setPatch(uint8_t V)
   {
      const FmPatch &Patch = *Voices[V].Patch;
      setOperator(operatorOf(V), Patch.Modulator);
      setOperator(operatorOf(V) + CarrierOffset, Patch.Carrier);
      write(0xC0 + V, Patch.Feedback);
      setLevels(V);
   }

   void setOperator(uint8_t Operator, const FmOperator &To)
   {
      write(0x20 + Operator, To.Multiple);
      write(0x60 + Operator, To.AttackDecay);
      write(0x80 + Operator, To.SustainRelease);
      write(0xE0 + Operator, To.Wave);
   }

   void setLevels(uint8_t V)
   {
      const FmPatch &Patch = *Voices[V].Patch;
      const uint8_t Softer = attenuation(Voices[V].Velocity) + attenuation(partOf(Voices[V].Channel).Volume);
      const bool ModulatorIsHeard = Patch.Feedback & Additive;
      write(0x40 + operatorOf(V), ModulatorIsHeard ? soften(Patch.Modulator.Level, Softer) : Patch.Modulator.Level);
      write(0x40 + operatorOf(V) + CarrierOffset, soften(Patch.Carrier.Level, Softer));
   }

   // General MIDI has the level go with the square of a velocity or volume.
   static uint8_t attenuation(uint8_t Value)
   {
      return Value ? (uint8_t)lroundf(2 * StepsPerDecade * log10f(127.0f / Value)) : LevelBits;
   }

   static uint8_t soften(uint8_t Level, uint8_t By)
   {
      const uint8_t Steps = (Level & LevelBits) + By;
      return (Level & ~LevelBits) | (Steps < LevelBits ? Steps : LevelBits);
   }

   void setPitch(uint8_t V)
   {
      const float Semitones = Voices[V].PlayedAt + BendSemitones * partOf(Voices[V].Channel).Bend / BendCentre;
      float Number = 440 * exp2f((Semitones - 69) / 12) * (1 << 20) / SampleHz;
      uint8_t Block = 0;
      for (; Number >= 1023.5f && Block < 7; Block++) Number /= 2;
      const uint16_t FNumber = Number < 1023 ? (uint16_t)lroundf(Number) : 1023;
      write(0xA0 + V, FNumber & 0xFF);
      OctaveAndHigh[V] = Block << 2 | FNumber >> 8;
      write(0xB0 + V, OctaveAndHigh[V] | (Voices[V].KeyOn ? KeyOnBit : 0));
   }

   void keyOff(uint8_t V)
   {
      Voices[V].KeyOn = false;
      write(0xB0 + V, OctaveAndHigh[V]);
   }

   static uint8_t operatorOf(uint8_t V) { return V / 3 * 8 + V % 3; }

   void write(uint8_t Register, uint8_t Value) { Writes.push({Now, Register, Value}); }

   SfxWriteQueue &Writes;
   Part Parts[ChannelCount];
   Voice Voices[VoiceCount]{};
   uint8_t OctaveAndHigh[VoiceCount]{};
   uint32_t Strikes = 0, Now = 0;
};
