// SPDX-License-Identifier: MIT
//
// Plays MIDI to the Sound Expander's keyboard while a C64 scans it as Commodore's software does.
//
//   keyboard_harness <first-stamp> < script
//
// Script lines, in order of time:
//   m <us> <type> <channel> <data1> <data2>    a MIDI message
//   u <us>                                     the MIDI device is unplugged
//   s <us>                                     the C64 scans; prints the eight rows
//   r <us> <row>                               the C64 reads one row once; prints the eight, the others as up
//   t <us>                                     the C64 reads the OPL's status
#include <cstdio>
#include <cstdlib>
#include <deque>

#include "MidiNotes.h"
#include "SfxDevice.h"

static constexpr uint32_t CpuHz = 816000000;
static constexpr uint64_t LoopUs = 20, ReadUs = 10;
static constexpr int ReadsPerRow = 33, FirstRowPort = 0x08, StatusPort = 0x60;

static SfxDevice Sfx;
static MidiNotes<SfxKeyboard> Notes(Sfx.Keyboard);
static uint32_t FirstStamp;
static uint64_t LoopedAt;

struct Event
{
   char Kind;
   unsigned long long Us;
   unsigned Type, Channel, Data1, Data2;
};
static std::deque<Event> Script;

static uint32_t stampAt(uint64_t Us) { return FirstStamp + (uint32_t)(Us * (CpuHz / 1000000)); }

static bool isForMidi(const Event &Next) { return Next.Kind == 'm' || Next.Kind == 'u'; }

static void receive(const Event &Next)
{
   if (Next.Kind == 'u') Notes.releaseAll();
   else Notes.receive(Next.Type, Next.Channel, Next.Data1, Next.Data2);
}

static void runLoopUntil(uint64_t Us)
{
   for (; LoopedAt + LoopUs <= Us; LoopedAt += LoopUs)
   {
      for (; !Script.empty() && isForMidi(Script.front()) && Script.front().Us <= LoopedAt + LoopUs; Script.pop_front()) receive(Script.front());
      Sfx.Keyboard.update(stampAt(LoopedAt + LoopUs));
   }
}

// loop() has taken the time when the interrupt comes with the read, and so updates with a time before the read's.
static uint8_t readPort(int Port, uint64_t Us)
{
   runLoopUntil(Us);
   const uint8_t Value = Sfx.read(Port);
   Sfx.finishRead(Port, stampAt(Us) + CpuHz / 1000000);
   Sfx.Keyboard.update(stampAt(Us));
   return Value;
}

static uint8_t readRow(int Row, uint64_t Us) { return readPort(FirstRowPort + Row, Us); }

static void print(const uint8_t (&Rows)[SfxKeyboard::RowCount])
{
   for (int Row = 0; Row < SfxKeyboard::RowCount; Row++) printf("%02X%c", Rows[Row], Row == SfxKeyboard::RowCount - 1 ? '\n' : ' ');
   fflush(stdout);
}

static void scan(uint64_t Us)
{
   uint8_t Rows[SfxKeyboard::RowCount];
   for (int Row = SfxKeyboard::RowCount - 1; Row >= 0; Row--)
   {
      Rows[Row] = 0xFF;
      for (int Read = 0; Read < ReadsPerRow; Read++, Us += ReadUs) Rows[Row] &= readRow(Row, Us);
   }
   print(Rows);
}

static void readOnce(int Row, uint64_t Us)
{
   uint8_t Rows[SfxKeyboard::RowCount];
   for (uint8_t &Keys : Rows) Keys = 0xFF;
   Rows[Row] = readRow(Row, Us);
   print(Rows);
}

int main(int argc, char **argv)
{
   if (argc != 2) return 2;
   FirstStamp = strtoul(argv[1], nullptr, 0);
   Sfx.begin(CpuHz);

   char Line[80];
   while (fgets(Line, sizeof Line, stdin))
   {
      Event Next{};
      const int Fields = sscanf(Line, "%c %llu %u %u %u %u", &Next.Kind, &Next.Us, &Next.Type, &Next.Channel, &Next.Data1, &Next.Data2);
      const bool Valid = (Next.Kind == 'm' && Fields == 6) || (Next.Kind == 'r' && Fields == 3 && Next.Type < SfxKeyboard::RowCount)
         || ((Next.Kind == 'u' || Next.Kind == 's' || Next.Kind == 't') && Fields == 2);
      if (!Valid) return 2;
      Script.push_back(Next);
   }
   while (!Script.empty())
   {
      const Event Next = Script.front();
      if (isForMidi(Next))
      {
         runLoopUntil(Next.Us + LoopUs);
         continue;
      }
      Script.pop_front();
      if (Next.Kind == 's') scan(Next.Us);
      else if (Next.Kind == 't') readPort(StatusPort, Next.Us);
      else readOnce(Next.Type, Next.Us);
   }
}
