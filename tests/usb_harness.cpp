// SPDX-License-Identifier: MIT
//
//   usb_harness <loudest> <refused> <unplug> < hex
//
// Plugs in a device for each configuration on stdin, one a line, and prints each request it gets, with
// the data sent, and each start and stop of the stream. The device answers a request for its loudest
// volume with <loudest>, refuses the requests whose bRequestType:bRequest:wValue is in the
// comma-separated <refused>, and is unplugged after <unplug> requests, or once it is set up if that is 0.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "UsbAudioOut.h"

static constexpr uint32_t Halted = 0x40;

static setup_t Setup;
static uint8_t *Buffer;
static bool Queued, TimerRunning;

bool USBHost::queue_Control_Transfer(Device_t *, setup_t *Request, void *Data, USBDriver *)
{
   Setup = *Request;
   Buffer = static_cast<uint8_t *>(Data);
   return Queued = true;
}

void USBDriverTimer::start(uint32_t) { TimerRunning = true; }
void USBDriverTimer::stop() { TimerRunning = false; }

bool iso_out_start(Device_t *, uint32_t Endpoint, uint32_t Length, iso_out_fill_t, void *)
{
   printf("start %u %u\n", (unsigned)Endpoint, (unsigned)Length);
   return true;
}

void iso_out_stop() { puts("stop"); }

static void complete(USBDriver &Driver, uint32_t Token)
{
   Transfer_t Done = {};
   Done.qtd.token = Token;
   Driver.control(&Done);
}

// As followup_Error() does for a request refused in its status stage: whatever its callback queues is
// taken off the pipe unsent, and reported as refused.
static void refuse(USBDriver &Driver)
{
   complete(Driver, Halted);
   if (!Queued) return;
   Queued = false;
   complete(Driver, Halted);
}

static void answer(USBDriver &Driver, int Loudest, const std::string &Refused)
{
   char Name[16];
   snprintf(Name, sizeof Name, "%02x:%02x:%04x", Setup.bmRequestType, Setup.bRequest, Setup.wValue);
   printf("%s %04x", Name, Setup.wIndex);
   const bool In = Setup.bmRequestType & 0x80;
   for (int Num = 0; !In && Num < Setup.wLength; Num++) printf(" %02x", Buffer[Num]);
   printf("\n");

   Queued = false;
   if (Refused.find(Name) != std::string::npos) return refuse(Driver);
   if (In)
   {
      Buffer[0] = (uint8_t)Loudest;
      Buffer[1] = (uint8_t)(Loudest >> 8);
   }
   complete(Driver, 0);
}

static void plugIn(USBDriver &Driver, Device_t &Device, std::vector<uint8_t> &Bytes)
{
   if (Driver.claim(&Device, 0, Bytes.data(), Bytes.size())) return;
   for (size_t At = 0; At < Bytes.size() && !Driver.device; At += Bytes[At])
   {
      if (Bytes[At + 1] == 4 && Driver.claim(&Device, 1, &Bytes[At], Bytes.size() - At)) Driver.device = &Device;
   }
}

static void serve(USBDriver &Driver, int Loudest, const std::string &Refused, int Unplug)
{
   for (int Requests = 0; Queued || TimerRunning;)
   {
      if (Queued)
      {
         answer(Driver, Loudest, Refused);
         if (++Requests == Unplug) return;
      }
      else
      {
         TimerRunning = false;
         Driver.timer_event(nullptr);
      }
   }
}

int main(int argc, char **argv)
{
   if (argc != 4) return 2;
   USBHost Host;
   static UsbAudioOut Dongle(Host, nullptr, nullptr);
   USBDriver &Driver = Dongle;

   for (std::string Line; std::getline(std::cin, Line);)
   {
      std::istringstream In(Line);
      std::vector<uint8_t> Bytes;
      for (unsigned Byte; In >> std::hex >> Byte;) Bytes.push_back((uint8_t)Byte);

      Device_t Device;
      plugIn(Driver, Device, Bytes);
      serve(Driver, atoi(argv[1]), argv[2], atoi(argv[3]));
      if (Driver.device) Driver.disconnect();
      Driver.device = nullptr;
      Queued = false;
      if (TimerRunning) puts("timer still running");
      TimerRunning = false;
   }
   return 0;
}
