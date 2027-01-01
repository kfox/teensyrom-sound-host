// SPDX-License-Identifier: MIT
//
// Runs the Sound Expander device and renderer on a simulated C64 bus.
//
//   device_harness <options> < script
//
// Script lines, in bus cycle order:
//   w <cycle> <address> <value>    the C64 writes IO2
//   r <cycle> <address>            the C64 reads IO2; prints the byte, or -- when nothing answers
//   e <cycle>                      the end
//
// Ends with "queue high <n> dropped <n>" on stdout.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "SfxDevice.h"
#include "SfxRenderer.h"

struct Options
{
   OplModel Model = OplModel::YM3526;
   uint32_t CpuHz = 816000000;
   uint32_t BusHz = 1022727;
   uint32_t FirstStamp = 0;
   uint32_t RenderEvery = 1;   // bus cycles between two turns of the render loop
   const char *Pcm = nullptr;
};

struct Access
{
   char Kind;
   uint64_t Cycle;
   unsigned Address, Value;
};

static Options parseOptions(int argc, char **argv)
{
   Options O;
   for (int i = 1; i + 1 < argc; i += 2)
   {
      const char *Value = argv[i + 1];
      if (!strcmp(argv[i], "--model")) O.Model = !strcmp(Value, "YM3812") ? OplModel::YM3812 : OplModel::YM3526;
      else if (!strcmp(argv[i], "--bus-hz")) O.BusHz = strtoul(Value, nullptr, 0);
      else if (!strcmp(argv[i], "--first-stamp")) O.FirstStamp = strtoul(Value, nullptr, 0);
      else if (!strcmp(argv[i], "--render-every")) O.RenderEvery = strtoul(Value, nullptr, 0);
      else if (!strcmp(argv[i], "--pcm")) O.Pcm = Value;
      else { fprintf(stderr, "unknown option %s\n", argv[i]); exit(2); }
   }
   return O;
}

static std::vector<Access> readScript()
{
   std::vector<Access> Script;
   char Line[80];
   while (fgets(Line, sizeof Line, stdin))
   {
      Access A{};
      unsigned long long Cycle;
      if (sscanf(Line, "%c %llu %i %i", &A.Kind, &Cycle, (int *)&A.Address, (int *)&A.Value) < 2)
      {
         fprintf(stderr, "bad script line: %s", Line);
         exit(2);
      }
      A.Cycle = Cycle;
      Script.push_back(A);
   }
   return Script;
}

static void perform(SfxDevice &Sfx, const Access &A, uint32_t Now)
{
   const uint8_t Address = A.Address;
   if (A.Kind == 'w' && Sfx.answersWrite(Address)) Sfx.write(Address, A.Value, Now);
   if (A.Kind != 'r') return;
   if (Sfx.answersRead(Address)) printf("%02X\n", Sfx.read(Address));
   else printf("--\n");
}

static SfxDevice Sfx;
static SfxRenderer Renderer;

int main(int argc, char **argv)
{
   const Options O = parseOptions(argc, argv);
   const std::vector<Access> Script = readScript();
   FILE *Pcm = O.Pcm ? fopen(O.Pcm, "wb") : nullptr;

   Sfx.begin(O.CpuHz);
   if (!Renderer.begin(O.Model, O.CpuHz, O.FirstStamp)) return 1;

   size_t Next = 0;
   for (uint64_t Cycle = 0; Next < Script.size(); Cycle++)
   {
      const uint32_t Now = O.FirstStamp + (uint32_t)(Cycle * O.CpuHz / O.BusHz);
      for (; Next < Script.size() && Script[Next].Cycle <= Cycle; Next++) perform(Sfx, Script[Next], Now);
      Sfx.busCycle(Now);

      if (Cycle % O.RenderEvery) continue;
      while (Renderer.blockIsDue(Now))
      {
         int16_t Block[SfxRenderer::BlockSamples];
         Renderer.renderBlock(Sfx.Writes, Block);
         if (Pcm) fwrite(Block, sizeof Block, 1, Pcm);
      }
   }
   if (Pcm) fclose(Pcm);
   printf("queue high %u dropped %u\n", Sfx.Writes.highWater(), Sfx.Writes.dropped());
}
