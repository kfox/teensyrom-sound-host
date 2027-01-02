// SPDX-License-Identifier: MIT
//
//   digimax_harness <bus-hz> <first-stamp> <render-every> <out.pcm> < script
//
// Script lines are "<cycle> <address> <value>" in bus cycle order; the last cycle ends the run.
#include <cstdio>
#include <cstdlib>
#include <deque>

#include "DigiMaxRenderer.h"

static constexpr uint32_t CpuHz = 816000000;

struct SnoopedWrite { uint32_t Stamp; uint16_t Address; uint8_t Data; };

struct WriteQueue
{
   const SnoopedWrite *front() const { return Writes.empty() ? nullptr : &Writes.front(); }
   void pop() { Writes.pop_front(); }
   std::deque<SnoopedWrite> Writes;
};

static bool watched(unsigned Address)
{
   return (Address >= DigiMax::UserPortFirst && Address <= DigiMax::UserPortLast)
      || (Address >= DigiMax::CartridgeFirst && Address <= DigiMax::CartridgeLast);
}

int main(int argc, char **argv)
{
   if (argc != 5) return 2;
   const uint32_t BusHz = strtoul(argv[1], nullptr, 0), FirstStamp = strtoul(argv[2], nullptr, 0);
   const uint32_t RenderEvery = strtoul(argv[3], nullptr, 0);
   FILE *Pcm = fopen(argv[4], "wb");
   if (!Pcm) return 1;

   static DigiMaxRenderer Renderer;
   WriteQueue Queue;
   Renderer.begin(CpuHz, FirstStamp);
   unsigned long long WriteCycle;
   unsigned Address, Value;
   for (uint64_t Cycle = 0; scanf("%llu %u %u", &WriteCycle, &Address, &Value) == 3;)
   {
      for (; Cycle <= WriteCycle; Cycle++)
      {
         const uint32_t Now = FirstStamp + (uint32_t)(Cycle * CpuHz / BusHz);
         if (Cycle == WriteCycle && watched(Address)) Queue.Writes.push_back({Now, (uint16_t)Address, (uint8_t)Value});
         if (Cycle % RenderEvery) continue;
         while (Renderer.blockIsDue(Now))
         {
            StereoFrame Block[DigiMaxRenderer::BlockSamples];
            Renderer.renderBlock(Queue, Block);
            fwrite(Block, sizeof Block, 1, Pcm);
         }
      }
   }
   return fclose(Pcm);
}
