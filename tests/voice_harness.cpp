// SPDX-License-Identifier: MIT
//
// Runs the Magic Voice's device and renderer on a simulated C64 bus.
//
//   voice_harness <render-every> <first-stamp> <out.pcm> < script
//
// Script lines, in bus cycle order:
//   w <cycle> <address> <value>   the C64 writes IO2
//   r <cycle> <address>           the C64 reads IO2; prints the byte, or - when the module does not answer
//   m <cycle> <address>           prints the offset in the module's ROM of the byte there, or -
//   l <cycle>                     prints the lines the module holds low, or -
//   f <cycle> <nibbles>           from here, feeds these hex digits as the module's software does: whenever
//                                 the FIFO is ready
//   x <cycle>                     the C64's reset
//   e <cycle>                     the end
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "MagicVoiceDevice.h"
#include "VoiceRenderer.h"

static constexpr uint32_t CpuHz = 816000000, BusHz = 1022727;
static constexpr uint8_t PortA = 0x80, ShiftIn = 0x10, Ready = 0x80;

struct Access
{
   char Kind;
   uint64_t Cycle;
   unsigned Address, Value;
   std::string Nibbles;
};

static std::vector<Access> readScript()
{
   std::vector<Access> Script;
   for (std::string Line; std::getline(std::cin, Line);)
   {
      std::istringstream In(Line);
      Access A{};
      In >> A.Kind >> A.Cycle;
      if (A.Kind == 'f') In >> A.Nibbles;
      else In >> A.Address >> A.Value;
      Script.push_back(A);
   }
   return Script;
}

static MagicVoiceDevice Voice;
static VoiceRenderer Renderer;
static std::string Feeding;

static void printLines()
{
   std::string Low;
   if (Voice.gameIsLow()) Low += " game";
   if (Voice.exromIsLow()) Low += " exrom";
   if (Voice.nmiIsLow()) Low += " nmi";
   puts(Low.empty() ? "-" : Low.c_str() + 1);
}

static void perform(const Access &A)
{
   switch (A.Kind)
   {
      case 'w': if (Voice.answers(A.Address)) Voice.write(A.Address, A.Value); break;
      case 'r':
         if (Voice.answers(A.Address)) printf("%02X\n", Voice.read(A.Address));
         else puts("-");
         break;
      case 'm':
         if (Voice.romAnswers(A.Address)) printf("%04X\n", (unsigned)Voice.romOffset(A.Address));
         else puts("-");
         break;
      case 'l': printLines(); break;
      case 'f': Feeding += A.Nibbles; break;
      case 'x': Voice.reset(); Renderer.reset(); break;
   }
}

static void feed()
{
   if (Feeding.empty() || !(Voice.read(PortA) & Ready)) return;
   const uint8_t Nibble = std::stoi(Feeding.substr(0, 1), nullptr, 16);
   Feeding.erase(0, 1);
   Voice.write(PortA, Nibble);
   Voice.write(PortA, Nibble | ShiftIn);
}

int main(int argc, char **argv)
{
   if (argc != 4) return 2;
   const uint32_t RenderEvery = strtoul(argv[1], nullptr, 0), FirstStamp = strtoul(argv[2], nullptr, 0);
   FILE *Pcm = fopen(argv[3], "wb");
   if (!Pcm) return 1;
   const std::vector<Access> Script = readScript();

   Voice.reset();
   Renderer.begin(CpuHz, FirstStamp);
   size_t Next = 0;
   for (uint64_t Cycle = 0; Next < Script.size(); Cycle++)
   {
      for (; Next < Script.size() && Script[Next].Cycle == Cycle; Next++) perform(Script[Next]);
      feed();
      Voice.busCycle();
      if (Cycle % RenderEvery) continue;
      const uint32_t Now = FirstStamp + (uint32_t)(Cycle * CpuHz / BusHz);
      while (Renderer.sampleIsDue(Now))
         Renderer.renderSample(Voice.Speech, [Pcm](int16_t Sample) { fwrite(&Sample, sizeof Sample, 1, Pcm); });
   }
   return fclose(Pcm);
}
