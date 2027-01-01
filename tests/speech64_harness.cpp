// SPDX-License-Identifier: MIT
//
// Runs the Speech 64's device and renderer on a simulated C64 bus.
//
//   speech64_harness play <chip-rom> <bus-hz> <render-every> <first-stamp> <out.pcm> < script
//   speech64_harness chip <chip-rom> <out.pcm>          the chip's own samples of allophone 0
//   speech64_harness prepare <.s64 file> <out.s64>      prints whether the host takes the file
//
// Script lines, in bus cycle order:
//   w <cycle> <address> <value>   the C64 writes IO1
//   r <cycle> <address>           the C64 reads IO1; prints the byte
//   a <cycle> <address> <read>    the C64 reads (1) or writes (0) this address
//   l <cycle>                     prints whether /GAME and /EXROM are low
//   s <cycle> <address> <value>   from here, writes this to IO1 once the chip stands by, and prints the cycles it then takes
//   x <cycle>                     the C64's reset
//   e <cycle>                     the end
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "AllophoneRenderer.h"
#include "Speech64Device.h"
#include "Speech64Roms.h"

static constexpr uint32_t CpuHz = 816000000;
static constexpr uint8_t Standby = 0x80;

struct Access { char Kind; uint64_t Cycle; unsigned Address, Value; };

static Speech64Device Device;
static AllophoneRenderer Renderer;
static std::deque<Access> ToSay;
static bool Saying;
static uint64_t SaidAt;

static bool readFile(const char *Path, void *Into, size_t Bytes)
{
   FILE *In = fopen(Path, "rb");
   return In && fread(Into, 1, Bytes, In) == Bytes && !fclose(In);
}

static int prepare(const char *From, const char *To)
{
   Speech64Roms Roms;
   if (!readFile(From, &Roms, sizeof Roms)) return 1;
   puts(Roms.prepareChip() ? "taken" : "refused");
   FILE *Out = fopen(To, "wb");
   return !(Out && fwrite(&Roms, sizeof Roms, 1, Out) == 1 && !fclose(Out));
}

static int speakOnChip(const char *From, const char *To)
{
   static uint8_t Rom[Sp0256::RomBytes];
   FILE *Pcm = fopen(To, "wb");
   if (!Pcm || !readFile(From, Rom, sizeof Rom)) return 1;
   Sp0256 Chip;
   Chip.begin(Rom);
   bool Given = false;
   auto giveOnce = [&Given](uint8_t &Address) { Address = 0; return !Given && (Given = true); };
   do
   {
      const int16_t Sample = Chip.sample(giveOnce);
      fwrite(&Sample, sizeof Sample, 1, Pcm);
   } while (!Given || !Chip.standsBy());
   return fclose(Pcm);
}

static void perform(const Access &A)
{
   switch (A.Kind)
   {
      case 'w': Device.write(A.Address, A.Value); break;
      case 'r': printf("%02X\n", Device.read()); break;
      case 'a': if (Device.switchesRom(A.Address, A.Value)) Device.switchRom(); break;
      case 'l': puts(Device.linesAreLow() ? "low" : "high"); break;
      case 's': ToSay.push_back(A); break;
      case 'x': Device.reset(); Renderer.reset(); break;
   }
}

static void say(uint64_t Cycle)
{
   if (!(Device.read() & Standby)) return;
   if (Saying) printf("%llu\n", (unsigned long long)(Cycle - SaidAt));
   Saying = !ToSay.empty();
   if (!Saying) return;
   Device.write(ToSay.front().Address, ToSay.front().Value);
   ToSay.pop_front();
   SaidAt = Cycle;
}

static int play(char **Args)
{
   static uint8_t Rom[Sp0256::RomBytes];
   if (!readFile(Args[0], Rom, sizeof Rom)) return 1;
   const uint32_t BusHz = strtoul(Args[1], nullptr, 0), RenderEvery = strtoul(Args[2], nullptr, 0), FirstStamp = strtoul(Args[3], nullptr, 0);
   FILE *Pcm = fopen(Args[4], "wb");
   if (!Pcm) return 1;

   std::vector<Access> Script;
   for (std::string Line; std::getline(std::cin, Line);)
   {
      Access A{};
      std::istringstream(Line) >> A.Kind >> A.Cycle >> A.Address >> A.Value;
      Script.push_back(A);
   }

   Device.reset();
   Renderer.begin(Rom, CpuHz, FirstStamp);
   Renderer.setBusHz(BusHz);
   size_t Next = 0;
   for (uint64_t Cycle = 0; Next < Script.size(); Cycle++)
   {
      for (; Next < Script.size() && Script[Next].Cycle == Cycle; Next++) perform(Script[Next]);
      say(Cycle);
      if (Cycle % RenderEvery) continue;
      const uint32_t Now = FirstStamp + (uint32_t)(Cycle * CpuHz / BusHz);
      while (Renderer.sampleIsDue(Now))
      {
         const int16_t Sample = Renderer.renderSample(Device.Speech, Device.clockSteps());
         fwrite(&Sample, sizeof Sample, 1, Pcm);
      }
   }
   return fclose(Pcm);
}

int main(int argc, char **argv)
{
   if (argc == 4 && !strcmp(argv[1], "prepare")) return prepare(argv[2], argv[3]);
   if (argc == 4 && !strcmp(argv[1], "chip")) return speakOnChip(argv[2], argv[3]);
   if (argc == 7 && !strcmp(argv[1], "play")) return play(argv + 2);
   return 2;
}
