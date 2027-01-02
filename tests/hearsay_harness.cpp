// SPDX-License-Identifier: MIT
//
// Runs the Hearsay 1000's device and renderer on a simulated C64 bus.
//
//   hearsay_harness <bus-hz> <render-every> <first-stamp> <out.pcm> < script
//
// Script lines, in bus cycle order:
//   w <cycle> <address> <value>   the C64 writes
//   r <cycle> <address>           the C64 reads; prints the byte where the chip answers
//   l <cycle>                     prints whether /GAME and /EXROM are low
//   t <cycle> <flag> <count>      from here, prints the cycles from each time this status flag is set to the next, <count> times
//   x <cycle>                     the C64's reset
//   e <cycle>                     the end
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "HearsayDevice.h"
#include "HearsayRenderer.h"

static constexpr uint32_t CpuHz = 816000000;

struct Access { char Kind; uint64_t Cycle; unsigned Address, Value; };

static HearsayDevice Device;
static HearsayRenderer Renderer;

static void onBus(const Access &A)
{
   const uint8_t Low = A.Address & 0xFF;
   if (A.Address >> 8 == 0xDE) Device.switchRom(false);
   if (A.Address >> 8 != 0xDF) return;
   if (HearsayDevice::switchesRomIn(Low)) Device.switchRom(true);
   if (!HearsayDevice::isChip(Low)) return;
   if (A.Kind == 'w') Device.writeChip(Low, A.Value);
   else
   {
      printf("%02X\n", Device.readChip(Low));
      Device.finishChipRead(Low);
   }
}

class Watch
{
public:
   void start(unsigned StatusFlag, unsigned Count) { Flag = StatusFlag; Left = Count; Started = false; }

   void look(uint64_t Cycle)
   {
      if (!Left) return;
      const bool IsSet = Device.Speech.status() & Flag;
      Device.Speech.clearTimerFlags();
      if (!IsSet) return;
      if (Started)
      {
         printf("%llu\n", (unsigned long long)(Cycle - Since));
         Left--;
      }
      Started = true;
      Since = Cycle;
   }

private:
   unsigned Flag = 0, Left = 0;
   bool Started = false;
   uint64_t Since = 0;
};

static Watch Timer;

static void perform(const Access &A)
{
   switch (A.Kind)
   {
      case 'w':
      case 'r': onBus(A); break;
      case 'l': puts(Device.linesAreLow() ? "low" : "high"); break;
      case 't': Device.Speech.clearTimerFlags(); Device.busCycle(); Timer.start(A.Address, A.Value); break;
      case 'x': Device.reset(); break;
   }
}

int main(int argc, char **argv)
{
   if (argc != 5) return 2;
   const uint32_t BusHz = strtoul(argv[1], nullptr, 0), RenderEvery = strtoul(argv[2], nullptr, 0), FirstStamp = strtoul(argv[3], nullptr, 0);
   FILE *Pcm = fopen(argv[4], "wb");
   if (!Pcm) return 1;

   std::vector<Access> Script;
   for (std::string Line; std::getline(std::cin, Line);)
   {
      Access A{};
      std::istringstream(Line) >> A.Kind >> A.Cycle >> A.Address >> A.Value;
      Script.push_back(A);
   }

   Device.reset();
   Renderer.begin(CpuHz, FirstStamp);
   size_t Next = 0;
   for (uint64_t Cycle = 0; Next < Script.size(); Cycle++)
   {
      for (; Next < Script.size() && Script[Next].Cycle == Cycle; Next++) perform(Script[Next]);
      Timer.look(Cycle);
      Device.busCycle();
      if (Cycle % RenderEvery) continue;
      const uint32_t Now = FirstStamp + (uint32_t)(Cycle * CpuHz / BusHz);
      while (Renderer.sampleIsDue(Now))
      {
         const int16_t Sample = Renderer.renderSample(Device.Speech);
         fwrite(&Sample, sizeof Sample, 1, Pcm);
      }
   }
   return fclose(Pcm);
}
