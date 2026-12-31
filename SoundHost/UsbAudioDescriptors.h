// SPDX-License-Identifier: MIT
//
// Reads what a USB Audio Class 1 output needs from a device's configuration
// descriptor: the setting that plays 16-bit stereo, and its volume and mute.
// Adapted from Wes Biggs's teensyrom-snoop (MIT).
#pragma once

#include <stdint.h>

class UsbAudioDescriptors
{
public:
   struct Playback
   {
      uint8_t Interface = 0, Alternate = 0, Endpoint = 0, Terminal = 0;
   };

   // Channel 0 is the master control of a feature unit.
   struct Channels
   {
      uint8_t Count = 0, Channel[2] = {};
   };

   struct FeatureUnit
   {
      uint8_t Id = 0;   // 0 when the device has none
      Channels Mute, Volume;
   };

   // `Start` is an interface descriptor and `Length` runs to the end of the configuration.
   UsbAudioDescriptors(const uint8_t *Start, uint32_t Length) : Start(Start), End(Start + Length) {}

   bool isControlInterface() const { return isAudioInterface(SubclassControl); }

   uint8_t interfaceNumber() const { return Start[2]; }

   // The first alternate setting of this interface that takes 16-bit stereo PCM at RateHz. An asynchronous
   // endpoint is passed over: it sets its own rate, over a feedback endpoint the host stack cannot read.
   bool findPlayback(uint32_t RateHz, Playback &Found) const
   {
      if (!isAudioInterface(SubclassStreaming)) return false;
      for (const uint8_t *D = Start; D; D = next(D))
      {
         if (D[1] != TypeInterface) continue;
         if (D[0] < InterfaceLength || D[2] != interfaceNumber()) return false;
         if (settingPlays(D, RateHz, Found)) return true;
      }
      return false;
   }

   // The feature unit that a stream entering at `Terminal` passes through. `this` is the control interface.
   FeatureUnit featureUnitAfter(uint8_t Terminal) const
   {
      uint8_t Source = Terminal;
      for (uint8_t Hop = 0; Hop < MaxHops; Hop++)
      {
         const uint8_t *Unit = unitFedBy(Source);
         if (!Unit) break;
         if (Unit[2] == UnitFeature) return readFeatureUnit(Unit);
         Source = Unit[3];
      }
      return FeatureUnit();
   }

private:
   static constexpr uint8_t TypeInterface = 4, TypeEndpoint = 5, TypeAssociation = 11;
   static constexpr uint8_t TypeClassInterface = 0x24;
   static constexpr uint8_t ClassAudio = 1, SubclassControl = 1, SubclassStreaming = 2;
   static constexpr uint8_t UnitMixer = 4, UnitSelector = 5, UnitFeature = 6, UnitProcessing = 7, UnitExtension = 8;
   static constexpr uint8_t StreamGeneral = 1, StreamFormat = 2, FormatTypeI = 1, FormatPcm = 1;
   static constexpr uint8_t ControlMute = 0x01, ControlVolume = 0x02;
   static constexpr uint8_t TransferIsochronous = 1, SyncAsynchronous = 1;
   static constexpr uint8_t InterfaceLength = 9, EndpointLength = 7;
   static constexpr uint8_t ChannelCount = 2, BytesPerSample = 2;
   static constexpr uint8_t MaxHops = 8;   // a device whose units feed each other in a circle ends here

   static uint32_t read16(const uint8_t *P) { return P[0] | P[1] << 8; }
   static uint32_t read24(const uint8_t *P) { return P[0] | P[1] << 8 | P[2] << 16; }

   bool isWhole(const uint8_t *D) const { return End - D >= 2 && D[0] >= 2 && D[0] <= End - D; }

   const uint8_t *next(const uint8_t *D) const
   {
      const uint8_t *Following = D + D[0];
      return isWhole(Following) ? Following : nullptr;
   }

   const uint8_t *nextInSetting(const uint8_t *D) const
   {
      const uint8_t *Following = next(D);
      return Following && Following[1] != TypeInterface && Following[1] != TypeAssociation ? Following : nullptr;
   }

   bool isAudioInterface(uint8_t Subclass) const
   {
      return isWhole(Start) && Start[0] >= InterfaceLength && Start[1] == TypeInterface &&
         Start[5] == ClassAudio && Start[6] == Subclass;
   }

   bool settingPlays(const uint8_t *Setting, uint32_t RateHz, Playback &Found) const
   {
      bool Pcm = false, Format = false, Output = false;
      Found.Interface = Setting[2];
      Found.Alternate = Setting[3];
      for (const uint8_t *D = nextInSetting(Setting); D; D = nextInSetting(D))
      {
         if (D[1] == TypeClassInterface && D[0] >= 7 && D[2] == StreamGeneral)
         {
            Found.Terminal = D[3];
            Pcm = read16(D + 5) == FormatPcm;
         }
         else if (D[1] == TypeClassInterface && D[0] >= 8 && D[2] == StreamFormat) Format = formatFits(D, RateHz);
         else if (D[1] == TypeEndpoint && D[0] >= EndpointLength && endpointPlays(D, RateHz))
         {
            Found.Endpoint = D[2];
            Output = true;
         }
      }
      return Pcm && Format && Output;
   }

   static bool formatFits(const uint8_t *D, uint32_t RateHz)
   {
      return D[3] == FormatTypeI && D[4] == ChannelCount && D[5] == BytesPerSample && D[6] == BytesPerSample * 8 &&
         ratesInclude(D, RateHz);
   }

   static bool ratesInclude(const uint8_t *D, uint32_t RateHz)
   {
      const uint8_t *Rates = D + 8;
      const uint8_t Listed = D[7], Room = (D[0] - 8) / 3;
      if (Listed == 0) return Room >= 2 && read24(Rates) <= RateHz && RateHz <= read24(Rates + 3);   // a range
      for (uint8_t Num = 0; Num < Listed && Num < Room; Num++)
      {
         if (read24(Rates + Num * 3) == RateHz) return true;
      }
      return false;
   }

   static bool endpointPlays(const uint8_t *D, uint32_t RateHz)
   {
      const bool Out = !(D[2] & 0x80);
      const uint32_t MaxPacket = read16(D + 4) & 0x7FF;
      return Out && (D[3] & 3) == TransferIsochronous && (D[3] >> 2 & 3) != SyncAsynchronous &&
         MaxPacket >= RateHz / 1000 * ChannelCount * BytesPerSample;
   }

   const uint8_t *unitFedBy(uint8_t Source) const
   {
      for (const uint8_t *D = nextInSetting(Start); D; D = nextInSetting(D))
      {
         if (D[1] == TypeClassInterface && D[0] >= 7 && hasSource(D, Source)) return D;
      }
      return nullptr;
   }

   static bool hasSource(const uint8_t *D, uint8_t Source)
   {
      switch (D[2])
      {
         case UnitFeature: return D[4] == Source;
         case UnitMixer:
         case UnitSelector: return listIncludes(D, 4, Source);
         case UnitProcessing:
         case UnitExtension: return listIncludes(D, 6, Source);
         default: return false;   // terminals and the header feed nothing onwards
      }
   }

   static bool listIncludes(const uint8_t *D, uint8_t CountAt, uint8_t Source)
   {
      for (uint32_t At = CountAt + 1; At <= (uint32_t)CountAt + D[CountAt] && At < D[0]; At++)
      {
         if (D[At] == Source) return true;
      }
      return false;
   }

   static FeatureUnit readFeatureUnit(const uint8_t *D)
   {
      FeatureUnit Unit;
      Unit.Id = D[3];
      Unit.Mute = channelsWith(D, ControlMute);
      Unit.Volume = channelsWith(D, ControlVolume);
      return Unit;
   }

   static Channels channelsWith(const uint8_t *D, uint8_t Control)
   {
      const uint8_t *Controls = D + 6;
      const uint32_t ControlSize = D[5];
      Channels With;
      for (uint8_t Channel = 0; Channel <= ChannelCount; Channel++)
      {
         if (6 + Channel * ControlSize >= D[0] - 1u || !(Controls[Channel * ControlSize] & Control)) continue;
         With.Channel[With.Count++] = Channel;
         if (Channel == 0) break;
      }
      return With;
   }

   const uint8_t *const Start, *const End;
};
