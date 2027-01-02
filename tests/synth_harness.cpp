// SPDX-License-Identifier: MIT
//
//   synth_harness <out.pcm> < script
//
// Script lines are "<us> <type> <channel> <data1> <data2>" in order of time, where type 0 is the controller
// being unplugged. The last one ends the run.
// Prints the register writes as "<us> <register> <value>". The samples are at the chip's rate.
#include <cstdio>
#include <cstdlib>

#include "FmSynth.h"
#include "MidiNotes.h"
#include "SfxRenderer.h"

static constexpr uint32_t CpuHz = 816000000, CyclesPerUs = CpuHz / 1000000;
static constexpr unsigned Unplugged = 0;

static SfxWriteQueue Writes, Seen;
static FmSynth Synth(Seen);
static MidiNotes<FmSynth> Notes(Synth);
static SfxRenderer Renderer;

static void receive(unsigned Type, unsigned Channel, unsigned Data1, unsigned Data2)
{
   if (Type == Unplugged)
   {
      Notes.releaseAll();
      Synth.centreBends();
      return;
   }
   Notes.receive(Type, Channel, Data1, Data2);
   Synth.adjust(Type, Channel, Data1, Data2);
}

static void printAndQueueWrites(unsigned long long Us)
{
   for (; const SfxWrite *Write = Seen.front(); Seen.pop())
   {
      printf("%llu %u %u\n", Us, Write->Register, Write->Value);
      Writes.push(*Write);
   }
}

static void renderUntil(uint32_t Now, FILE *Pcm)
{
   while (Renderer.blockIsDue(Now))
   {
      int16_t Block[SfxRenderer::BlockSamples];
      Renderer.renderBlock(Writes, Block);
      fwrite(Block, sizeof Block, 1, Pcm);
   }
}

int main(int argc, char **argv)
{
   FILE *Pcm = argc == 2 ? fopen(argv[1], "wb") : nullptr;
   if (!Pcm || !Renderer.begin(OplModel::YM3812, CpuHz, 0)) return 1;
   Synth.begin(0);
   printAndQueueWrites(0);

   unsigned long long Us, Rendered = 0;
   unsigned Type, Channel, Data1, Data2;
   while (scanf("%llu %u %u %u %u", &Us, &Type, &Channel, &Data1, &Data2) == 5)
   {
      for (; Rendered < Us; Rendered += 100) renderUntil((uint32_t)(Rendered * CyclesPerUs), Pcm);
      Synth.setNow((uint32_t)(Us * CyclesPerUs));
      receive(Type, Channel, Data1, Data2);
      printAndQueueWrites(Us);
   }
   return fclose(Pcm);
}
