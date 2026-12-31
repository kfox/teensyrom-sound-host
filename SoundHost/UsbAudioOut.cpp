// SPDX-License-Identifier: MIT
#include <Arduino.h>

#include "UsbAudioOut.h"

// USB 2.0 9.4 and USB Audio 1.0 appendix A
static constexpr uint8_t StandardToInterface = 0x01, ClassToEndpoint = 0x22, ClassToInterface = 0x21, ClassFromInterface = 0xA1;
static constexpr uint8_t RequestSetInterface = 11, RequestSetCurrent = 0x01, RequestGetMax = 0x83;
static constexpr uint8_t ControlSamplingRate = 0x01, ControlMute = 0x01, ControlVolume = 0x02;
static constexpr uint32_t TokenHalted = 0x40;
static constexpr uint32_t RefusalMicros = 1000;

FLASHMEM UsbAudioOut::UsbAudioOut(USBHost &, iso_out_fill_t Fill, void *Context) : Fill(Fill), FillContext(Context), AfterRefusal(this)
{
   contribute_Transfers(Transfers, sizeof(Transfers) / sizeof(Transfers[0]));
   driver_ready_for_device(this);
}

FLASHMEM bool UsbAudioOut::claim(Device_t *Device, int Type, const uint8_t *Descriptors, uint32_t Length)
{
   const bool WholeDevice = Type == 0;
   if (WholeDevice)
   {
      ControlDescriptors = nullptr;
      return false;
   }

   const UsbAudioDescriptors Interface(Descriptors, Length);
   if (Interface.isControlInterface())
   {
      ControlDescriptors = Descriptors;
      ControlLength = Length;
      return false;
   }

   UsbAudioDescriptors::Playback Found;
   if (!Interface.findPlayback(SampleRate, Found)) return false;

   UsbAudioDescriptors::FeatureUnit Unit;
   if (ControlDescriptors)
   {
      const UsbAudioDescriptors Control(ControlDescriptors, ControlLength);
      Unit = Control.featureUnitAfter(Found.Terminal);
      FeatureUnitIndex = Unit.Id << 8 | Control.interfaceNumber();
   }
   Playback = Found;
   device = Device;   // the caller sets it too, but only once this returns
   planSetup(Unit);
   sendStep();
   return true;
}

FLASHMEM void UsbAudioOut::planSetup(const UsbAudioDescriptors::FeatureUnit &Unit)
{
   StepCount = CurrentStep = 0;
   addStep(Request::SetInterface);
   addStep(Request::SetRate);
   if (Unit.Volume.Count) addStep(Request::GetMaxVolume, Unit.Volume.Channel[0]);
   for (uint8_t Num = 0; Num < Unit.Volume.Count; Num++) addStep(Request::SetVolume, Unit.Volume.Channel[Num]);
   for (uint8_t Num = 0; Num < Unit.Mute.Count; Num++) addStep(Request::Unmute, Unit.Mute.Channel[Num]);
}

FLASHMEM void UsbAudioOut::sendStep()
{
   const Step &Now = Steps[CurrentStep];
   switch (Now.What)
   {
      case Request::SetInterface:
         send(StandardToInterface, RequestSetInterface, Playback.Alternate, Playback.Interface, 0);
         break;
      case Request::SetRate:   // for a device with a single rate too: an AB13X dongle stays silent without it
         Data[0] = (uint8_t)SampleRate;
         Data[1] = (uint8_t)(SampleRate >> 8);
         Data[2] = (uint8_t)(SampleRate >> 16);
         send(ClassToEndpoint, RequestSetCurrent, ControlSamplingRate << 8, Playback.Endpoint, 3);
         break;
      case Request::GetMaxVolume:
         send(ClassFromInterface, RequestGetMax, ControlVolume << 8 | Now.Channel, FeatureUnitIndex, 2);
         break;
      case Request::SetVolume:
         Data[0] = (uint8_t)Volume;
         Data[1] = (uint8_t)((uint16_t)Volume >> 8);
         send(ClassToInterface, RequestSetCurrent, ControlVolume << 8 | Now.Channel, FeatureUnitIndex, 2);
         break;
      case Request::Unmute:
         Data[0] = 0;
         send(ClassToInterface, RequestSetCurrent, ControlMute << 8 | Now.Channel, FeatureUnitIndex, 1);
         break;
   }
}

FLASHMEM void UsbAudioOut::send(uint8_t RequestType, uint8_t Code, uint16_t Value, uint16_t Index, uint16_t Length)
{
   mk_setup(Setup, RequestType, Code, Value, Index, Length);
   queue_Control_Transfer(device, &Setup, Length ? Data : nullptr, this);
}

// A refused request is passed over, except the one that selects the stream: the device may play without the others.
FLASHMEM void UsbAudioOut::control(const Transfer_t *Transfer)
{
   const bool Refused = Transfer->qtd.token & TokenHalted;
   const Request Done = Steps[CurrentStep].What;

   if (Done == Request::SetInterface && Refused) return;
   if (Done == Request::SetRate) Streaming = iso_out_start(device, Playback.Endpoint, PacketBytes, Fill, FillContext);
   if (Done == Request::GetMaxVolume)
   {
      const int16_t Loudest = Refused ? 0 : (int16_t)(Data[0] | Data[1] << 8);
      Volume = min(Loudest, (int16_t)0);   // 0 dB, or as near as the device goes
   }
   if (++CurrentStep == StepCount) return;
   // USBHost_t36 may discard what is queued from a refused request's callback: followup_Error() clears the pipe after it.
   if (Refused) AfterRefusal.start(RefusalMicros);
   else sendStep();
}

FLASHMEM void UsbAudioOut::disconnect()
{
   AfterRefusal.stop();
   if (Streaming) iso_out_stop();
   Streaming = false;
}
