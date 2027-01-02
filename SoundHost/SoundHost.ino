// SPDX-License-Identifier: MIT
//
// The sound host: a TeensyROM+ extension host that answers as a Commodore Sound
// Expander, a Magic Voice, a Currah Speech 64 or a Hearsay 1000, or plays what the
// C64 writes to its SID or to a DigiMax, or what comes in over MIDI. The C64 starts to BASIC and loads its software from a
// drive. The sound goes to a USB audio device on the USB host port. The menu button
// goes back to the TeensyROM menu.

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
#include "AllophoneRenderer.h"
#include "AudioOutput.h"
#include "DigiMaxRenderer.h"
#include "Engine.h"
#include "FmSynth.h"
#include "HearsayDevice.h"
#include "HearsayRenderer.h"
#include "MagicVoiceDevice.h"
#include "MidiNotes.h"
#include "SfxDevice.h"
#include "SfxRenderer.h"
#include "SidRenderer.h"
#include "Speech64Device.h"
#include "Speech64Roms.h"
#include "UsbAudioOut.h"
#include "VoiceRenderer.h"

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
static constexpr uint32_t DetailNoVoiceRom = 0xFFFFFFFD;
static constexpr uint16_t SidFirst = 0xD400, SidLast = 0xD41F;
static_assert(CpuHz % SidRenderer::SampleRate == 0, "SidRenderer counts whole CPU cycles per sample");
static_assert(CpuHz % T6721a::SampleRate == 0, "VoiceRenderer counts whole CPU cycles per sample");
static_assert(CpuHz % AllophoneRenderer::SampleRate == 0, "AllophoneRenderer counts whole CPU cycles per sample");
static_assert(CpuHz % DigiMaxRenderer::SampleRate == 0, "DigiMaxRenderer counts whole CPU cycles per sample");
static_assert(CpuHz % HearsayRenderer::SampleRate == 0, "HearsayRenderer counts whole CPU cycles per sample");

extern "C" uint32_t set_arm_clock(uint32_t frequency);

SfxDevice Sfx;
SfxRenderer SfxPlayer;
WriteSnoop<> SnoopedWrites;   // one engine runs at a time
SidRenderer SidPlayer;
DigiMaxRenderer DigiMaxPlayer;
MagicVoiceDevice Voice;
VoiceRenderer VoicePlayer;
Speech64Device Allophones;
AllophoneRenderer AllophonePlayer;
HearsayDevice Hearsay;
HearsayRenderer HearsayPlayer;
union
{
   uint8_t MagicVoice[MagicVoiceDevice::RomBytes];
   Speech64Roms Speech64;
   uint8_t Hearsay[2][HearsayDevice::RomHalfBytes];
} Roms;   // one engine runs at a time
Engine Playing = Engine::SoundExpander;
AudioOutput Output;

static void FillAudioPacket(void *Context, uint8_t *Packet, uint32_t Bytes)
{
   static_cast<StereoRing *>(Context)->readPacket(Packet, Bytes / 4);
}

USBHost UsbHost;
USBHub Hubs[] = { UsbHost, UsbHost };
UsbAudioOut Dongle(UsbHost, FillAudioPacket, &Output.Ring);
MIDIDevice MidiIn(UsbHost);
MidiNotes<SfxKeyboard> ExpanderKeys(Sfx.Keyboard);
FmSynth Synth(Sfx.Writes);   // in place of the C64, which is not connected then
MidiNotes<FmSynth> SynthNotes(Synth);

FASTRUN void IO2Hndlr_SoundExpander(uint8_t Address, bool R_Wn)
{
   if (R_Wn)
   {
      if (!Sfx.answersRead(Address)) return;
      DataPortWriteWait(Sfx.read(Address));
      Sfx.finishRead(Address, LastCycCnt);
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

FASTRUN void SnoopWrites(uint16_t Address, bool R_Wn)
{
   if (!R_Wn && SnoopedWrites.watches(Address)) SnoopedWrites.push({StartCycCnt, Address, DataPortWaitRead()});
}

// A read while BA is low is one the halted CPU repeats, or the VIC's. Answering the VIC would fight the
// RAM for the bus, and a repeated $DF87 would find its interrupts already taken.
#define CpuTakesThisRead GP9_BA(ReadGPIO9)

FASTRUN bool MagicVoiceRom(uint16_t Address, bool R_Wn)
{
   if (!R_Wn || !MagicVoiceDevice::romAnswers(Address) || !CpuTakesThisRead) return false;
   DataPortWriteWait(Roms.MagicVoice[MagicVoiceDevice::romOffset(Address)]);
   return true;
}

FASTRUN void DriveMagicVoiceLines()
{
   if (Voice.exromIsLow()) SetExROMAssert;
   else SetExROMDeassert;
   if (Voice.gameIsLow())
   {
      SetGameAssert;
      fBusSnoop = &MagicVoiceRom;
   }
   else
   {
      SetGameDeassert;
      fBusSnoop = NULL;
   }
}

FASTRUN void IO2Hndlr_MagicVoice(uint8_t Address, bool R_Wn)
{
   if (!MagicVoiceDevice::answers(Address)) return;
   if (R_Wn)
   {
      if (CpuTakesThisRead) DataPortWriteWait(Voice.read(Address));
      return;
   }
   Voice.write(Address, DataPortWaitRead());
   DriveMagicVoiceLines();
}

FASTRUN void CycleHndlr_MagicVoice(bool R_Wn)
{
   Voice.busCycle();
   if (Voice.nmiIsLow()) SetNMIAssert;
   else SetNMIDeassert;
}

stcIOHandlers IOHndlr_MagicVoice =
{
   "Magic Voice",
   NULL,
   NULL,
   IO2Hndlr_MagicVoice,
   NULL,
   NULL,
   NULL,
   CycleHndlr_MagicVoice,
};

FASTRUN void DriveGameAndExrom(bool Low)
{
   if (Low)
   {
      SetGameAssert;
      SetExROMAssert;
   }
   else
   {
      SetGameDeassert;
      SetExROMDeassert;
   }
}

FASTRUN void SwitchSpeech64Rom(uint16_t Address, bool R_Wn)
{
   if (!Speech64Device::switchesRom(Address, R_Wn) || !CpuTakesThisRead) return;
   Allophones.switchRom();
   while (GP6_Phi2(ReadGPIO6)) ;   // the C64 is still reading the byte from the ROM it is about to lose
   DriveGameAndExrom(Allophones.linesAreLow());
}

FASTRUN void IO1Hndlr_Speech64(uint8_t Address, bool R_Wn)
{
   if (R_Wn) DataPortWriteWait(Allophones.read());
   else Allophones.write(Address, DataPortWaitRead());
}

stcIOHandlers IOHndlr_Speech64 =
{
   "Speech 64",
   NULL,
   IO1Hndlr_Speech64,
   NULL,
   NULL,
   NULL,
   NULL,
   NULL,
};

FASTRUN void SwitchHearsayRom(bool In)
{
   Hearsay.switchRom(In);
   DriveGameAndExrom(Hearsay.linesAreLow());
}

FASTRUN void IO1Hndlr_Hearsay(uint8_t Address, bool R_Wn)
{
   SwitchHearsayRom(false);
}

FASTRUN void IO2Hndlr_Hearsay(uint8_t Address, bool R_Wn)
{
   if (HearsayDevice::switchesRomIn(Address)) SwitchHearsayRom(true);
   if (!HearsayDevice::isChip(Address)) return;
   if (!R_Wn)
   {
      Hearsay.writeChip(Address, DataPortWaitRead());
      return;
   }
   // The C64 starts to miss answers some 30 ns later than this, so all else waits. The reads that a
   // halted CPU repeats do not get here: the C64's PLA selects no I/O for them.
   DataPortWriteWait(Hearsay.readChip(Address));
   Hearsay.finishChipRead(Address);
}

FASTRUN void CycleHndlr_Hearsay(bool R_Wn)
{
   Hearsay.busCycle();
}

stcIOHandlers IOHndlr_Hearsay =
{
   "Hearsay 1000",
   NULL,
   IO1Hndlr_Hearsay,
   IO2Hndlr_Hearsay,
   NULL,
   NULL,
   NULL,
   CycleHndlr_Hearsay,
};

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
   const uint32_t Lost = Sfx.Writes.dropped() + SnoopedWrites.dropped();
   const uint32_t MostWaiting = max(Sfx.Writes.highWater(), SnoopedWrites.highWater());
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

FLASHMEM const char *LaunchedFile()
{
   static VmLaunchRecord Launch;
   if (!SD.begin(BUILTIN_SDCARD) || !VmRegistry::consume(Launch)) ReturnToMenu(DetailNoLaunchRecord);
   return Launch.content;
}

FLASHMEM void ConnectSoundExpander()
{
   Sfx.begin(F_CPU_ACTUAL);
   IOHandler[IOH_None] = &IOHndlr_SoundExpander;
}

FLASHMEM void ConnectSid()
{
   SnoopedWrites.watch(SidFirst, SidLast);
   fBusSnoopLate = &SnoopWrites;
}

FLASHMEM void ConnectDigiMax()
{
   SnoopedWrites.watch(DigiMax::UserPortFirst, DigiMax::UserPortLast);
   SnoopedWrites.watch(DigiMax::CartridgeFirst, DigiMax::CartridgeLast);
   fBusSnoopLate = &SnoopWrites;
}

FLASHMEM void ReadRoms(const char *Path, void *Into, uint32_t Bytes)
{
   File Rom = SD.open(Path);
   if (!Rom || Rom.size() != Bytes || Rom.read(Into, Bytes) != Bytes) ReturnToMenu(DetailNoVoiceRom);
}

FLASHMEM void ConnectMagicVoice(const char *RomPath)
{
   ReadRoms(RomPath, &Roms.MagicVoice, sizeof Roms.MagicVoice);
   Voice.reset();
   DriveMagicVoiceLines();
   IOHandler[IOH_None] = &IOHndlr_MagicVoice;
}

FLASHMEM void ConnectSpeech64(const char *RomPath)
{
   ReadRoms(RomPath, &Roms.Speech64, sizeof Roms.Speech64);
   if (!Roms.Speech64.prepareChip()) ReturnToMenu(DetailNoVoiceRom);
   HIROM_Image = Roms.Speech64.Cartridge;
   HIROM_Mask = Speech64Device::RomBytes - 1;
   Allophones.reset();
   DriveGameAndExrom(Allophones.linesAreLow());
   fBusSnoopLate = &SwitchSpeech64Rom;
   IOHandler[IOH_None] = &IOHndlr_Speech64;
}

FLASHMEM void ConnectHearsay(const char *RomPath)
{
   ReadRoms(RomPath, &Roms.Hearsay, sizeof Roms.Hearsay);
   LOROM_Image = Roms.Hearsay[0];
   HIROM_Image = Roms.Hearsay[1];
   LOROM_Mask = HIROM_Mask = HearsayDevice::RomHalfBytes - 1;
   Hearsay.reset();
   DriveGameAndExrom(Hearsay.linesAreLow());
   IOHandler[IOH_None] = &IOHndlr_Hearsay;
}

FLASHMEM void Connect(const char *Launched)
{
   switch (Playing)
   {
      case Engine::SoundExpander:
      case Engine::SoundExpanderYm3812: ConnectSoundExpander(); break;
      case Engine::MagicVoice: ConnectMagicVoice(Launched); break;
      case Engine::Speech64: ConnectSpeech64(Launched); break;
      case Engine::Hearsay: ConnectHearsay(Launched); break;
      case Engine::DigiMax: ConnectDigiMax(); break;
      case Engine::MidiSynth: break;
      default: ConnectSid(); break;
   }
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

FLASHMEM void StartSoundExpander(OplModel Model)
{
   if (!SfxPlayer.begin(Model, F_CPU_ACTUAL, ARM_DWT_CYCCNT)) ReturnToMenu(DetailOutOfMemory);
}

FLASHMEM void StartPlayer()
{
   switch (Playing)
   {
      case Engine::SoundExpander: StartSoundExpander(OplModel::YM3526); break;
      case Engine::SoundExpanderYm3812: StartSoundExpander(OplModel::YM3812); break;
      case Engine::MidiSynth:
         StartSoundExpander(OplModel::YM3812);
         Synth.begin(ARM_DWT_CYCCNT);
         break;
      case Engine::Sid6581: SidPlayer.begin(reSID::MOS6581, F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
      case Engine::Sid8580: SidPlayer.begin(reSID::MOS8580, F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
      case Engine::MagicVoice: VoicePlayer.begin(F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
      case Engine::Speech64: AllophonePlayer.begin(Roms.Speech64.Chip, F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
      case Engine::Hearsay: HearsayPlayer.begin(F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
      case Engine::DigiMax: DigiMaxPlayer.begin(F_CPU_ACTUAL, ARM_DWT_CYCCNT); break;
   }
}

FLASHMEM void setup()
{
   set_arm_clock(CpuHz);
   SetLEDOn;
   SetupPins();
   if (!LaunchedAsHost()) runMainTRApp();
   EEPROM.write(VM_EEP_BOOTIND_ADDR, VM_BOOT_SKIP_MIN);   // or a power cycle from here skips the user's autolaunch

   const char *Launched = LaunchedFile();
   Playing = engineFor(Launched);
   Connect(Launched);
   AttachBus();
   if (TimeVideoStdAtBoot() != 0xff) SetVideoStdDMATiming(MeasuredVidStd);
   StartPlayer();
   Output.begin();
   UsbHost.begin();
   ReleaseC64();
}

uint32_t MeasuredBusHz() { return MeasuredVidStd == 0 ? SidRenderer::PalHz : SidRenderer::NtscHz; }

bool MidiWasUnplugged()
{
   static bool WasPluggedIn = false;

   const bool Unplugged = WasPluggedIn && !MidiIn;
   WasPluggedIn = MidiIn;
   return Unplugged;
}

#define FLASHMEM_WITH_CALLEES FLASHMEM __attribute__((flatten))

FLASHMEM_WITH_CALLEES void TakeMidiForExpander()
{
   ExpanderKeys.receive(MidiIn.getType(), MidiIn.getChannel(), MidiIn.getData1(), MidiIn.getData2());
}

FLASHMEM_WITH_CALLEES void ReleaseExpanderKeys() { ExpanderKeys.releaseAll(); }

FLASHMEM_WITH_CALLEES void TakeMidiForSynth()
{
   SynthNotes.receive(MidiIn.getType(), MidiIn.getChannel(), MidiIn.getData1(), MidiIn.getData2());
   Synth.adjust(MidiIn.getType(), MidiIn.getChannel(), MidiIn.getData1(), MidiIn.getData2());
}

FLASHMEM_WITH_CALLEES void ForgetSynthController()
{
   SynthNotes.releaseAll();
   Synth.centreBends();
}

void PressExpanderKeys()
{
   while (MidiIn.read()) TakeMidiForExpander();
   if (MidiWasUnplugged()) ReleaseExpanderKeys();
   Sfx.Keyboard.update(ARM_DWT_CYCCNT);
}

void PlayOplBlock()
{
   static int16_t Block[SfxRenderer::BlockSamples];

   if (!SfxPlayer.blockIsDue(ARM_DWT_CYCCNT)) return;
   SfxPlayer.renderBlock(Sfx.Writes, Block);
   Output.write(Block);
}

void PlaySoundExpander()
{
   PressExpanderKeys();
   PlayOplBlock();
}

void PlayMidiSynth()
{
   Synth.setNow(ARM_DWT_CYCCNT);
   while (MidiIn.read()) TakeMidiForSynth();
   if (MidiWasUnplugged()) ForgetSynthController();
   PlayOplBlock();
}

void PlaySid()
{
   static int16_t Block[SidRenderer::BlockSamples];

   if (!SidPlayer.blockIsDue(ARM_DWT_CYCCNT)) return;
   SidPlayer.setBusHz(MeasuredBusHz());
   SidPlayer.renderBlock(SnoopedWrites, Block);
   for (const int16_t Sample : Block) Output.Ring.put(Sample);
}

void PlayDigiMax()
{
   static StereoFrame Block[DigiMaxRenderer::BlockSamples];

   if (!DigiMaxPlayer.blockIsDue(ARM_DWT_CYCCNT)) return;
   DigiMaxPlayer.renderBlock(SnoopedWrites, Block);
   for (const StereoFrame Frame : Block) Output.Ring.put(Frame);
}

bool C64IsInReset() { return !digitalReadFast(BiDir_Reset_PIN); }

// The module's start-up code runs again when the C64 is reset from outside.
void ResetMagicVoice()
{
   noInterrupts();
   Voice.reset();
   DriveMagicVoiceLines();
   interrupts();
   VoicePlayer.reset();
}

void PlayMagicVoice()
{
   if (C64IsInReset()) ResetMagicVoice();
   while (VoicePlayer.sampleIsDue(ARM_DWT_CYCCNT))
      VoicePlayer.renderSample(Voice.Speech, [](int16_t Sample) { Output.Ring.put(Sample); });
}

// A C64 reset while the cartridge's ROM is in would otherwise start BASIC from that ROM.
void ResetSpeech64()
{
   noInterrupts();
   Allophones.reset();
   DriveGameAndExrom(Allophones.linesAreLow());
   interrupts();
   AllophonePlayer.reset();
}

void PlaySpeech64()
{
   if (C64IsInReset()) ResetSpeech64();
   AllophonePlayer.setBusHz(MeasuredBusHz());
   while (AllophonePlayer.sampleIsDue(ARM_DWT_CYCCNT))
      Output.Ring.put(AllophonePlayer.renderSample(Allophones.Speech, Allophones.clockSteps()));
}

void ResetHearsay()
{
   noInterrupts();
   Hearsay.reset();
   DriveGameAndExrom(Hearsay.linesAreLow());
   interrupts();
}

void PlayHearsay()
{
   if (C64IsInReset()) ResetHearsay();
   while (HearsayPlayer.sampleIsDue(ARM_DWT_CYCCNT)) Output.Ring.put(HearsayPlayer.renderSample(Hearsay.Speech));
}

void loop()
{
   if (BtnPressed) ReturnToMenu(PlaybackReport());
   FollowVideoStd();
   UsbHost.Task();
   switch (Playing)
   {
      case Engine::SoundExpander:
      case Engine::SoundExpanderYm3812: PlaySoundExpander(); break;
      case Engine::MidiSynth: PlayMidiSynth(); break;
      case Engine::MagicVoice: PlayMagicVoice(); break;
      case Engine::Speech64: PlaySpeech64(); break;
      case Engine::Hearsay: PlayHearsay(); break;
      case Engine::DigiMax: PlayDigiMax(); break;
      default: PlaySid(); break;
   }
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
