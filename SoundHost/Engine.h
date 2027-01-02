// SPDX-License-Identifier: MIT
//
// Which sound chip the host plays, from the file selected in the TeensyROM menu.
#pragma once

#include <string.h>
#include <strings.h>

enum class Engine { SoundExpander, SoundExpanderYm3812, Sid6581, Sid8580, MagicVoice, Speech64, Hearsay, DigiMax, MidiSynth };

// The path is empty when the host was started from the launcher package's own cartridge.
inline Engine engineFor(const char *Path)
{
   const char *Slash = strrchr(Path, '/');
   const char *Name = Slash ? Slash + 1 : Path;
   const char *Extension = strrchr(Name, '.');
   if (Extension && !strcasecmp(Extension, ".mgv")) return Engine::MagicVoice;
   if (Extension && !strcasecmp(Extension, ".s64")) return Engine::Speech64;
   if (Extension && !strcasecmp(Extension, ".hsy")) return Engine::Hearsay;
   if (Extension && !strcasecmp(Extension, ".dmx")) return Engine::DigiMax;
   if (Extension && !strcasecmp(Extension, ".sfx") && !strncasecmp(Name, "midi", 4)) return Engine::MidiSynth;
   if (!Extension || strcasecmp(Extension, ".rsd"))
      return strstr(Name, "3812") ? Engine::SoundExpanderYm3812 : Engine::SoundExpander;
   return strstr(Name, "8580") ? Engine::Sid8580 : Engine::Sid6581;
}
