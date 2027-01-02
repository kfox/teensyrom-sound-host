// SPDX-License-Identifier: MIT
//
// Turns MIDI messages into notes struck and released, with the sustain pedal worked in.
// What plays them has strike(note, velocity, channel) and release(note, channel).
#pragma once

#include <stdint.h>

template <class Player>
class MidiNotes
{
public:
   explicit MidiNotes(Player &To) : To(To) {}

   // Type and Channel as MIDIDevice has them: the status without its channel, and 1 to 16.
   void receive(uint8_t Type, uint8_t Channel, uint8_t Data1, uint8_t Data2)
   {
      if (Type == NoteOn && Data2) strike(Data1 & 0x7F, Data2, Channel);
      else if (Type == NoteOn || Type == NoteOff) letGo(Data1 & 0x7F, Channel);
      else if (Type == ControlChange) control(Data1, Data2, Channel);
   }

   void releaseAll()
   {
      for (uint8_t Channel = 1; Channel <= Channels; Channel++) silence(Channel);
   }

private:
   static constexpr uint8_t NoteOff = 0x80, NoteOn = 0x90, ControlChange = 0xB0;
   static constexpr uint8_t SustainPedal = 64, AllSoundOff = 120, ResetControllers = 121, AllNotesOff = 123;
   static constexpr uint8_t PedalDown = 64;
   static constexpr uint8_t Notes = 128, Channels = 16;

   static uint16_t bitOf(uint8_t Channel) { return 1u << (Channel - 1); }

   void strike(uint8_t Note, uint8_t Velocity, uint8_t Channel)
   {
      Held[Note] |= bitOf(Channel);
      Sustained[Note] &= ~bitOf(Channel);
      To.strike(Note, Velocity, Channel);
   }

   void letGo(uint8_t Note, uint8_t Channel)
   {
      if (!(Held[Note] & bitOf(Channel))) return;
      Held[Note] &= ~bitOf(Channel);
      if (PedalsDown & bitOf(Channel)) Sustained[Note] |= bitOf(Channel);
      else To.release(Note, Channel);
   }

   void control(uint8_t Number, uint8_t Value, uint8_t Channel)
   {
      if (Number == SustainPedal && Value >= PedalDown) PedalsDown |= bitOf(Channel);
      else if (Number == SustainPedal || Number == ResetControllers) liftPedal(Channel);
      else if (Number == AllSoundOff || Number >= AllNotesOff) silence(Channel);
   }

   void liftPedal(uint8_t Channel)
   {
      PedalsDown &= ~bitOf(Channel);
      releaseIn(Sustained, Channel);
   }

   void silence(uint8_t Channel)
   {
      liftPedal(Channel);
      releaseIn(Held, Channel);
   }

   void releaseIn(uint16_t (&Sounding)[Notes], uint8_t Channel)
   {
      for (uint8_t Note = 0; Note < Notes; Note++)
      {
         if (!(Sounding[Note] & bitOf(Channel))) continue;
         Sounding[Note] &= ~bitOf(Channel);
         To.release(Note, Channel);
      }
   }

   Player &To;
   uint16_t Held[Notes]{}, Sustained[Notes]{};   // a bit for each channel
   uint16_t PedalsDown = 0;
};
