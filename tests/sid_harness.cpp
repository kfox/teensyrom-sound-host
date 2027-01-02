// SPDX-License-Identifier: GPL-2.0-or-later
//
//   sid_harness engine <path>...            prints the engine each launched file picks
//   sid_harness <play|reference> <6581|8580> <bus-hz> <first-stamp> <render-every> <out.pcm> < script
//
// Script lines are "<cycle> <address> <value>" in bus cycle order; the last cycle ends the run.
// play runs SidRenderer on CPU stamps; reference clocks reSID by the bus cycles themselves.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "Engine.h"
#include "SidRenderer.h"

static constexpr uint32_t CpuHz = 816000000;

struct Access { uint64_t Cycle; unsigned Address, Value; };
struct SnoopedWrite { uint32_t Stamp; uint16_t Address; uint8_t Data; };

struct WriteQueue
{
   const SnoopedWrite *front() const { return Writes.empty() ? nullptr : &Writes.front(); }
   void pop() { Writes.pop_front(); }
   std::deque<SnoopedWrite> Writes;
};

static std::vector<Access> readScript()
{
   std::vector<Access> Script;
   unsigned long long Cycle;
   for (Access A{}; scanf("%llu %u %u", &Cycle, &A.Address, &A.Value) == 3;)
   {
      A.Cycle = Cycle;
      Script.push_back(A);
   }
   return Script;
}

static void play(const std::vector<Access> &Script, reSID::chip_model Model, uint32_t BusHz,
   uint32_t FirstStamp, uint32_t RenderEvery, FILE *Pcm)
{
   static SidRenderer Renderer;
   WriteQueue Queue;
   Renderer.begin(Model, CpuHz, FirstStamp);
   Renderer.setBusHz(BusHz);
   size_t Next = 0;
   for (uint64_t Cycle = 0; Next < Script.size(); Cycle++)
   {
      const uint32_t Now = FirstStamp + (uint32_t)(Cycle * CpuHz / BusHz);
      for (; Next < Script.size() && Script[Next].Cycle == Cycle; Next++)
         Queue.Writes.push_back({Now, (uint16_t)Script[Next].Address, (uint8_t)Script[Next].Value});
      if (Cycle % RenderEvery) continue;
      while (Renderer.blockIsDue(Now))
      {
         int16_t Block[SidRenderer::BlockSamples];
         Renderer.renderBlock(Queue, Block);
         fwrite(Block, sizeof Block, 1, Pcm);
      }
   }
}

static void reference(const std::vector<Access> &Script, reSID::chip_model Model, uint32_t BusHz, FILE *Pcm)
{
   reSID::SID Chip;
   Chip.set_chip_model(Model);
   Chip.reset();
   uint64_t At = 0;
   const auto ClockTo = [&](uint64_t Cycle) { Chip.clock((int)(Cycle - At)); At = Cycle; };
   size_t Next = 0;
   for (uint64_t Num = 0;; Num++)
   {
      const double SampleCycle = (double)Num * BusHz / SidRenderer::SampleRate;
      if (SampleCycle > (double)Script.back().Cycle) return;
      for (; (double)Script[Next].Cycle <= SampleCycle; Next++)
      {
         ClockTo(Script[Next].Cycle);
         Chip.write(Script[Next].Address & 0x1F, Script[Next].Value);
         if (Next + 1 == Script.size()) return;
      }
      ClockTo((uint64_t)std::llround(SampleCycle));
      const int16_t Sample = (int16_t)Chip.output();
      fwrite(&Sample, sizeof Sample, 1, Pcm);
   }
}

static int engines(int Count, char **Paths)
{
   for (int Num = 0; Num < Count; Num++)
   {
      switch (engineFor(Paths[Num]))
      {
         case Engine::SoundExpander: puts("sfx"); break;
         case Engine::SoundExpanderYm3812: puts("3812"); break;
         case Engine::Sid6581: puts("6581"); break;
         case Engine::Sid8580: puts("8580"); break;
         case Engine::MagicVoice: puts("mgv"); break;
         case Engine::Speech64: puts("s64"); break;
         case Engine::Hearsay: puts("hsy"); break;
         case Engine::DigiMax: puts("dmx"); break;
         case Engine::MidiSynth: puts("midi"); break;
      }
   }
   return 0;
}

int main(int argc, char **argv)
{
   if (argc > 2 && !strcmp(argv[1], "engine")) return engines(argc - 2, argv + 2);
   if (argc != 7) return 2;
   const reSID::chip_model Model = !strcmp(argv[2], "8580") ? reSID::MOS8580 : reSID::MOS6581;
   const uint32_t BusHz = strtoul(argv[3], nullptr, 0);
   FILE *Pcm = fopen(argv[6], "wb");
   if (!Pcm) return 1;
   const std::vector<Access> Script = readScript();
   if (!strcmp(argv[1], "play"))
      play(Script, Model, BusHz, strtoul(argv[4], nullptr, 0), strtoul(argv[5], nullptr, 0), Pcm);
   else reference(Script, Model, BusHz, Pcm);
   return fclose(Pcm);
}
