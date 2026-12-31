// SPDX-License-Identifier: MIT
//
// The part of the core's USB host library that UsbAudioOut uses. usb_harness.cpp is the bus behind it.
#pragma once

#include <cstdint>

struct Device_t {};

struct setup_t
{
   uint8_t bmRequestType, bRequest;
   uint16_t wValue, wIndex, wLength;
};

struct Transfer_t
{
   struct { volatile uint32_t token; } qtd;
};

class USBDriver;

class USBDriverTimer
{
public:
   USBDriverTimer(USBDriver *) {}
   void start(uint32_t microseconds);
   void stop();
};

class USBHost
{
protected:
   static void contribute_Transfers(Transfer_t *, uint32_t) {}
   static void driver_ready_for_device(USBDriver *) {}
   static bool queue_Control_Transfer(Device_t *device, setup_t *setup, void *buffer, USBDriver *driver);
   static void mk_setup(setup_t &s, uint32_t type, uint32_t request, uint32_t value, uint32_t index, uint32_t length)
   {
      s = {(uint8_t)type, (uint8_t)request, (uint16_t)value, (uint16_t)index, (uint16_t)length};
   }
};

class USBDriver : public USBHost
{
public:
   virtual bool claim(Device_t *device, int type, const uint8_t *descriptors, uint32_t length) = 0;
   virtual void control(const Transfer_t *) {}
   virtual void timer_event(USBDriverTimer *) {}
   virtual void disconnect() = 0;

   Device_t *device = nullptr;
};
