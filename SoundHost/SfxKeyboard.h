// SPDX-License-Identifier: MIT
//
// The Sound Expander's full-size keyboard, its keys pressed by MIDI notes. The C64 finds out
// about a key only when it scans, so each press and each release stays until it has been scanned.
#pragma once

#include <stdint.h>

class SfxKeyboard
{
public:
   static constexpr uint8_t RowCount = 8, KeyCount = 61;
   static constexpr uint8_t LowestNote = 36;       // measured: the software plays key 0 as MIDI's note 36
   static constexpr uint8_t PercussionChannel = 10;

   void begin(uint32_t StampHz)
   {
      ScanGap = StampHz / 1000000 * ScanGapUs;
      LongestWait = StampHz / 1000 * LongestWaitMs;
   }

   uint8_t readRow(uint8_t Row) const { return Ports[Row]; }

   void finishRead(uint8_t Row, uint32_t Now) { ReadAt[Row] = Now; }

   void strike(uint8_t Note, uint8_t, uint8_t Channel)
   {
      if (!hasKey(Note, Channel)) return;
      const uint8_t Key = Note - LowestNote;
      Holders[Key] |= 1u << (Channel - 1);
      Keys[Key / 8].Held |= bitOf(Key);
      Keys[Key / 8].Struck |= bitOf(Key);
   }

   void release(uint8_t Note, uint8_t Channel)
   {
      if (!hasKey(Note, Channel)) return;
      const uint8_t Key = Note - LowestNote;
      Holders[Key] &= ~(1u << (Channel - 1));
      if (!Holders[Key]) Keys[Key / 8].Held &= ~bitOf(Key);
   }

   void update(uint32_t Now)
   {
      for (uint8_t Row = 0; Row < RowCount; Row++) updateRow(Row, Now);
   }

private:
   // Commodore's software reads a row 33 times in a scan, some 10 us apart or up to 62 us around a
   // VIC badline with sprites, and takes a key that was down in any of the reads as down.
   static constexpr uint32_t ScanGapUs = 80;
   // It scans at its tempo, every 55 ms at the slowest. Past this, nothing is scanning.
   static constexpr uint32_t LongestWaitMs = 100;

   struct RowOfKeys
   {
      uint8_t Held, Struck;       // what MIDI did: a strike waits here until the C64 has been shown it
      uint8_t Down;               // what the C64 is shown
      uint8_t Unscanned;          // keys that changed since the C64's last scan
      uint32_t ChangedAt, ReadAtChange, PausedAt;
   };

   static uint8_t bitOf(uint8_t Key) { return 1u << (Key % 8); }

   static bool hasKey(uint8_t Note, uint8_t Channel)
   {
      return Channel != PercussionChannel && Note >= LowestNote && Note < LowestNote + KeyCount;
   }

   void updateRow(uint8_t Row, uint32_t Now)
   {
      RowOfKeys &K = Keys[Row];
      const uint32_t LastRead = ReadAt[Row];
      const bool BeingRead = Now - LastRead + ScanGap < 2 * ScanGap;   // the interrupt may stamp a read after Now was taken
      if (!BeingRead) K.PausedAt = Now;
      else if (Now - K.PausedAt < LongestWait) return;
      else K.PausedAt = Now - LongestWait;   // a program that reads without a pause, for longer than the stamps take to wrap
      if (LastRead != K.ReadAtChange || Now - K.ChangedAt >= LongestWait) K.Unscanned = 0;

      const uint8_t Wanted = (K.Struck & ~K.Down) | (~K.Struck & K.Held);   // a key that is down goes up before a new strike
      const uint8_t Changed = (Wanted ^ K.Down) & ~K.Unscanned;
      if (!Changed) return;
      K.Down ^= Changed;
      K.Struck &= ~(Changed & K.Down);
      K.Unscanned |= Changed;
      K.ChangedAt = Now;
      K.ReadAtChange = LastRead;
      Ports[Row] = ~K.Down;
   }

   volatile uint8_t Ports[RowCount] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
   volatile uint32_t ReadAt[RowCount]{};
   RowOfKeys Keys[RowCount]{};
   uint16_t Holders[KeyCount]{};   // a bit for each channel
   uint32_t ScanGap = 0, LongestWait = 0;
};
