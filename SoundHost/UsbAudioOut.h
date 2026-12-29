// SPDX-License-Identifier: MIT
//
// Plays 48 kHz stereo on a USB Audio Class 1 device, such as a headphone
// dongle, on the USB host port. Adapted from Wes Biggs's teensyrom-snoop (MIT).
#pragma once

#include "Common/USBHost_t36/USBHost_t36.h"
#include "Common/USBHost_t36/iso_out.h"
#include "UsbAudioDescriptors.h"

class UsbAudioOut : public USBDriver
{
public:
   static constexpr uint32_t SampleRate = 48000;
   static constexpr uint32_t FramesPerPacket = SampleRate / 1000;
   static constexpr uint32_t PacketBytes = FramesPerPacket * 4;

   // Fill writes PacketBytes of 16-bit little-endian stereo, in the USB host interrupt.
   UsbAudioOut(USBHost &Host, iso_out_fill_t Fill, void *Context);

protected:
   bool claim(Device_t *Device, int Type, const uint8_t *Descriptors, uint32_t Length) override;
   void control(const Transfer_t *Transfer) override;
   void timer_event(USBDriverTimer *) override { sendStep(); }
   void disconnect() override;

private:
   enum class Request : uint8_t { SetInterface, SetRate, GetMaxVolume, SetVolume, Unmute };

   struct Step
   {
      Request What;
      uint8_t Channel;
   };

   void planSetup(const UsbAudioDescriptors::FeatureUnit &Unit);
   void addStep(Request What, uint8_t Channel = 0) { Steps[StepCount++] = {What, Channel}; }
   void sendStep();
   void send(uint8_t RequestType, uint8_t Code, uint16_t Value, uint16_t Index, uint16_t Length);

   const iso_out_fill_t Fill;
   void *const FillContext;

   setup_t Setup __attribute__((aligned(16)));
   uint8_t Data[4] __attribute__((aligned(4)));
   Transfer_t Transfers[3] __attribute__((aligned(32)));
   USBDriverTimer AfterRefusal;

   // The control interface of the device being enumerated; its streaming interfaces are offered after it.
   const uint8_t *ControlDescriptors = nullptr;
   uint32_t ControlLength = 0;

   UsbAudioDescriptors::Playback Playback;
   uint16_t FeatureUnitIndex = 0;
   Step Steps[7];   // one of each request, and a second channel's volume and mute
   uint8_t StepCount = 0, CurrentStep = 0;
   int16_t Volume = 0;
   bool Streaming = false;
};
