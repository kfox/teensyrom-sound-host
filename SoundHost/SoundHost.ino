// SPDX-License-Identifier: MIT
//
// The sound host: a TeensyROM+ extension host that answers as a Commodore Sound
// Expander, or plays what the C64 writes to its SID. It maps no cartridge ROM,
// so the C64 starts to BASIC and loads its software from a drive. The sound goes
// to a USB audio device on the USB host port. The menu button goes back to the
// TeensyROM menu.

#include <SD.h>
#include <EEPROM.h>
#include "Min_TeensyROM.h"
#include "Common/Common_Defs.h"
#include "Common/Menu_Regs.h"
#include "Common/DriveDirLoad.h"
#include "Common/IOHandlers.h"
#include "Common/MachineDetect.h"
#include "Common/VMHostABI.h"
#include "Common/VMFail.h"
#include "Common/VMRegistry.h"
#include "Common/WriteSnoop.h"
#include "AudioOutput.h"
#include "Engine.h"
#include "SfxDevice.h"
#include "SfxRenderer.h"
#include "SidRenderer.h"
#include "UsbAudioOut.h"

// The shared minimal sources declare these extern and expect one definition.
uint8_t RAM_Image[RAM_ImageSize];
volatile uint8_t BtnPressed = false;
volatile uint8_t EmulateVicCycles = false;
uint8_t CurrentIOHandler = IOH_None;
StructMenuItem DriveDirMenu;
char DriveDirPath[MaxPathLength];
uint16_t LOROM_Mask, HIROM_Mask;
Stream *CmdChannel = &Serial;

#include "Common/ISRs.c"

__attribute__((used, section(".vmhostid")))
const VmHostId vmHostId = { VM_HOSTID_MAGIC, VM_ABI, 0, 0, "SoundHost", VM_HOST_CODE_FLOOR };

static constexpr uint32_t CpuHz = 816000000;   // what the main firmware runs at
static constexpr uint8_t PHI2InterruptPriority = 16;
static constexpr uint32_t DetailOutOfMemory = 0xFFFFFFFF;
static constexpr uint32_t DetailNoLaunchRecord = 0xFFFFFFFE;
static constexpr uint16_t SidFirst = 0xD400, SidLast = 0xD41F;
static_assert(CpuHz % SidRenderer::SampleRate == 0, "SidRenderer counts whole CPU cycles per sample");

extern "C" uint32_t set_arm_clock(uint32_t frequency);

SfxDevice Sfx;
SfxRenderer SfxPlayer;
WriteSnoop<> SidWrites;
SidRenderer SidPlayer;
Engine Playing = Engine::SoundExpander;
AudioOutput Output;

static void FillAudioPacket(void *Context, uint8_t *Packet, uint32_t Bytes)
{
   static_cast<StereoRing *>(Context)->readPacket(Packet, Bytes / 4);
}

USBHost UsbHost;
USBHub Hubs[] = { UsbHost, UsbHost };
UsbAudioOut Dongle(UsbHost, FillAudioPacket, &Output.Ring);

FASTRUN void IO2Hndlr_SoundExpander(uint8_t Address, bool R_Wn)
{
   if (R_Wn)
   {
      if (Sfx.answersRead(Address)) DataPortWriteWait(Sfx.read(Address));
   }
   else if (Sfx.answersWrite(Address)) Sfx.write(Address, DataPortWaitRead(), LastCycCnt);
}

FASTRUN void CycleHndlr_SoundExpander(bool R_Wn)
{
   Sfx.busCycle(LastCycCnt);
}

stcIOHandlers IOHndlr_SoundExpander =
{
   "Sound Expander",
   NULL,
   NULL,
   IO2Hndlr_SoundExpander,
   NULL,
   NULL,
   NULL,
   CycleHndlr_SoundExpander,
};

FASTRUN void SnoopSid(uint16_t Address, bool R_Wn)
{
   if (!R_Wn && SidWrites.watches(Address)) SidWrites.push({StartCycCnt, Address, DataPortWaitRead()});
}

FLASHMEM void ReturnToMenu(uint32_t Detail)
{
   SetResetAssert;
   VmFail::set(VmFail::HostReturned, Detail);
   EEPROM.write(VM_EEP_BOOTIND_ADDR, VM_BOOT_FROM_MIN);
   delay(10);   // the EEPROM write finishes before the reset
   RebootTR();
   while (true) ;
}

// The menu prints this in hex as the host's return detail, $WWAAAQQQ: writes lost, gaps in the audio,
// and the most writes that ever waited to be rendered.
FLASHMEM uint32_t PlaybackReport()
{
   const iso_out_stats_t Usb = iso_out_stats();
   const uint32_t Gaps = Output.Ring.underruns() + Usb.errors + Usb.missed;
   const bool Sid = Playing != Engine::SoundExpander;
   const uint32_t Lost = Sid ? SidWrites.dropped() : Sfx.Writes.dropped();
   const uint32_t MostWaiting = Sid ? SidWrites.highWater() : Sfx.Writes.highWater();
   return min(Lost, 0xFFul) << 24 | min(Gaps, 0xFFFul) << 12 | MostWaiting;
}

FLASHMEM void SetupPins()
{
   for (uint8_t PinNum = 0; PinNum < sizeof(OutputPins); PinNum++) pinMode(OutputPins[PinNum], OUTPUT);
   SetAddrPortDirIn;
   SetAddrBufsIn;
   SetDataPortDirIn;
   SetDataBufIn;
   SetDMADeassert;
   SetIRQDeassert;
   SetNMIDeassert;
   SetGameDeassert;
   SetExROMDeassert;
   pinMode(BiDir_Reset_PIN, INPUT_PULLUP);
   SetResetAssert;
   pinMode(Special_Btn_In_PIN, INPUT_PULLUP);
   for (uint8_t PinNum = 0; PinNum < sizeof(InputPins); PinNum++) pinMode(InputPins[PinNum], INPUT);
   pinMode(Menu_Btn_In_PIN, INPUT_PULLUP);
   pinMode(PHI2_PIN, INPUT_PULLUP);
}

FLASHMEM bool LaunchedAsHost()
{
   uint32_t Magic = 0;
   char Marker[5]{};
   EEPROM.get(VM_EEP_MAGIC_ADDR, Magic);
   EEPreadNBuf(VM_EEP_BOOTNAME_ADDR, (uint8_t *)Marker, 4);
   return ReadButton != 0 && vm_eep_layout_ok(Magic) && strcmp(Marker, VM_HOST_MARKER) == 0;
}

FLASHMEM Engine LaunchedEngine()
{
   static VmLaunchRecord Launch;
   if (!SD.begin(BUILTIN_SDCARD) || !VmRegistry::consume(Launch)) ReturnToMenu(DetailNoLaunchRecord);
   return engineFor(Launch.content);
}

FLASHMEM void ConnectSoundExpander()
{
   Sfx.begin(F_CPU_ACTUAL);
   IOHandler[IOH_None] = &IOHndlr_SoundExpander;
}

FLASHMEM void ConnectSid()
{
   SidWrites.watch(SidFirst, SidLast);
   fBusSnoopLate = &SnoopSid;
}

FLASHMEM void AttachBus()
{
   CurrentIOHandler = IOH_None;
   attachInterrupt(digitalPinToInterrupt(Menu_Btn_In_PIN), isrButton, FALLING);
   attachInterrupt(digitalPinToInterrupt(PHI2_PIN), isrPHI2, RISING);
   NVIC_SET_PRIORITY(IRQ_GPIO6789, PHI2InterruptPriority);
}

FLASHMEM void ReleaseC64()
{
   SetResetInput;
   delay(50);
   Phi2ResetReleased();
   BtnPressed = false;
}

FLASHMEM void StartPlayer()
{
   if (Playing == Engine::SoundExpander)
   {
      if (!SfxPlayer.begin(F_CPU_ACTUAL, ARM_DWT_CYCCNT)) ReturnToMenu(DetailOutOfMemory);
      return;
   }
   SidPlayer.begin(Playing == Engine::Sid8580 ? reSID::MOS8580 : reSID::MOS6581, F_CPU_ACTUAL, ARM_DWT_CYCCNT);
}

FLASHMEM void setup()
{
   set_arm_clock(CpuHz);
   SetLEDOn;
   SetupPins();
   if (!LaunchedAsHost()) runMainTRApp();
   EEPROM.write(VM_EEP_BOOTIND_ADDR, VM_BOOT_SKIP_MIN);   // or a power cycle from here skips the user's autolaunch

   Playing = LaunchedEngine();
   if (Playing == Engine::SoundExpander) ConnectSoundExpander();
   else ConnectSid();
   AttachBus();
   if (TimeVideoStdAtBoot() != 0xff) SetVideoStdDMATiming(MeasuredVidStd);
   StartPlayer();
   Output.begin();
   UsbHost.begin();
   ReleaseC64();
}

void PlaySoundExpander()
{
   static int16_t Block[SfxRenderer::BlockSamples];

   if (!SfxPlayer.blockIsDue(ARM_DWT_CYCCNT)) return;
   SfxPlayer.renderBlock(Sfx.Writes, Block);
   Output.write(Block);
}

void PlaySid()
{
   static int16_t Block[SidRenderer::BlockSamples];

   if (!SidPlayer.blockIsDue(ARM_DWT_CYCCNT)) return;
   SidPlayer.setBusHz(MeasuredVidStd == 0 ? SidRenderer::PalHz : SidRenderer::NtscHz);
   SidPlayer.renderBlock(SidWrites, Block);
   for (const int16_t Sample : Block) Output.Ring.put(Sample);
}

void loop()
{
   if (BtnPressed) ReturnToMenu(PlaybackReport());
   FollowVideoStd();
   UsbHost.Task();
   if (Playing == Engine::SoundExpander) PlaySoundExpander();
   else PlaySid();
}

// MinimalBoot.ino, which this sketch replaces, is where the shared minimal sources find these.
void EEPwriteNBuf(uint16_t addr, const uint8_t *buf, uint8_t len)
{
   while (len--) EEPROM.write(addr + len, buf[len]);
}

void EEPwriteStr(uint16_t addr, const char *buf)
{
   EEPwriteNBuf(addr, (const uint8_t *)buf, strlen(buf) + 1);
}

void EEPreadNBuf(uint16_t addr, uint8_t *buf, uint16_t len)
{
   while (len--) buf[len] = EEPROM.read(addr + len);
}

void EEPreadStr(uint16_t addr, char *buf)
{
   uint16_t CharNum = 0;
   do
   {
      buf[CharNum] = EEPROM.read(addr + CharNum);
   } while (buf[CharNum++] != 0);
}
