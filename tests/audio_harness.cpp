// SPDX-License-Identifier: MIT
//
//   audio_harness resample <in.pcm> <out.pcm>   s16 at the chip's rate to s16 at 48 kHz
//   audio_harness ring < script                 p <first> <count> puts a ramp on both sides;
//                                               s <left> <right> <count> puts one frame many times;
//                                               g <frames> prints a packet, a side that differs from
//                                               the left after a slash; u prints the underruns
//   audio_harness describe < hex                prints what an AudioControl and an AudioStreaming
//                                               interface offer at 48 kHz, one configuration a line
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "AudioOutput.h"
#include "UsbAudioDescriptors.h"

static int resample(const char *In, const char *Out)
{
   static Resampler<OplTimers::MasterClockHz, SfxRenderer::MasterClocksPerSample, AudioOutput::OutputHz> Converter;
   FILE *From = fopen(In, "rb"), *To = fopen(Out, "wb");
   if (!From || !To) return 1;
   Converter.begin();
   for (int16_t Sample; fread(&Sample, sizeof Sample, 1, From) == 1;)
   {
      Converter.write(Sample, [To](int16_t Level) { fwrite(&Level, sizeof Level, 1, To); });
   }
   fclose(From);
   return fclose(To);
}

static int ring()
{
   static StereoRing Ring;
   for (std::string Line; std::getline(std::cin, Line);)
   {
      std::istringstream In(Line);
      char Command;
      int First, Count;
      In >> Command;
      if (Command == 'p')
      {
         In >> First >> Count;
         for (int Num = 0; Num < Count; Num++) Ring.put((int16_t)(First + Num));
      }
      else if (Command == 's')
      {
         int Left, Right;
         In >> Left >> Right >> Count;
         while (Count--) Ring.put(StereoFrame{(int16_t)Left, (int16_t)Right});
      }
      else if (Command == 'g')
      {
         In >> Count;
         std::vector<uint8_t> Packet(Count * 4);
         Ring.readPacket(Packet.data(), Count);
         for (int Num = 0; Num < Count; Num++)
         {
            const uint8_t *Frame = &Packet[Num * 4];
            printf("%d", (int16_t)(Frame[0] | Frame[1] << 8));
            if (memcmp(Frame, Frame + 2, 2)) printf("/%d", (int16_t)(Frame[2] | Frame[3] << 8));
            putchar(Num + 1 < Count ? ' ' : '\n');
         }
      }
      else printf("%u\n", Ring.underruns());
   }
   return 0;
}

static void print(const char *Name, const UsbAudioDescriptors::Channels &On)
{
   printf(" %s", Name);
   for (int Num = 0; Num < On.Count; Num++) printf("%c%d", Num ? ',' : '=', On.Channel[Num]);
}

// Offers each interface as USBHost_t36 does: from its descriptor to the end of the configuration.
static void describeConfiguration(const std::vector<uint8_t> &Bytes)
{
   // Exactly sized, so that a sanitizer sees a read past the end.
   const std::vector<uint8_t> Exact(Bytes.begin(), Bytes.end());
   const uint8_t *Control = nullptr, *End = Exact.data() + Exact.size();
   for (const uint8_t *D = Exact.data(); End - D >= 2 && D[0] >= 2; D += D[0])
   {
      if (D[0] > End - D) break;
      if (D[1] != 4) continue;
      const UsbAudioDescriptors Interface(D, End - D);
      if (Interface.isControlInterface()) Control = D;
      UsbAudioDescriptors::Playback Found;
      if (!Interface.findPlayback(48000, Found)) continue;
      printf("interface %d alternate %d endpoint %d", Found.Interface, Found.Alternate, Found.Endpoint);
      if (Control)
      {
         const auto Unit = UsbAudioDescriptors(Control, End - Control).featureUnitAfter(Found.Terminal);
         printf(" unit %d", Unit.Id);
         print("mute", Unit.Mute);
         print("volume", Unit.Volume);
      }
      printf("\n");
      return;
   }
   printf("none\n");
}

static int describe()
{
   for (std::string Line; std::getline(std::cin, Line);)
   {
      std::istringstream In(Line);
      std::vector<uint8_t> Bytes;
      for (unsigned Byte; In >> std::hex >> Byte;) Bytes.push_back((uint8_t)Byte);
      describeConfiguration(Bytes);
   }
   return 0;
}

int main(int argc, char **argv)
{
   if (argc == 4 && !strcmp(argv[1], "resample")) return resample(argv[2], argv[3]);
   if (argc == 2 && !strcmp(argv[1], "ring")) return ring();
   if (argc == 2 && !strcmp(argv[1], "describe")) return describe();
   return 2;
}
