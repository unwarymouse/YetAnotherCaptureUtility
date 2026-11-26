// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace yavcu {

// The checks are silent (plan 22, task 2c): the check modes that build.bat runs play their sound (the monitor of a source with
// sound, the sync beep) into a render path that Windows mixes as silence, so nothing is heard from the speakers. Every buffer a
// WASAPI render stream of this process hands back is marked AUDCLNT_BUFFERFLAGS_SILENT: the stream opens, starts, plays and
// moves between devices exactly as before, and libobs sees no difference, but the audio engine treats its samples as zeros.
// The change is to this process's memory only (one entry of the render client's function table in AudioSes.dll), so it ends
// with the process: no volume, mute or session setting is changed, nothing is written anywhere, and a crash leaves nothing
// behind. The live check, the first-run check and the viewer never call it.

// The environment variable that keeps the real sound in the checks (the owner's runs): "1" turns the silence off.
constexpr const char *kCheckSoundVariable = "YAVCU_CHECK_SOUND";

// True when YAVCU_CHECK_SOUND is "1".
bool CheckSoundWanted();

// Makes this process's sound silent, unless CheckSoundWanted(). Call once, early, before the engine starts; a second call does
// nothing. Returns true when the silence is on, or when there is no sound output device (nothing can be heard then either);
// *detail says which, or why it failed.
bool SilenceChecks(std::string *detail);

// True after SilenceChecks put the silence on.
bool ChecksSilent();

// The number of buffers made silent so far (0 when the silence is off): more than 0 once a sound has been played.
uint64_t SilencedBuffers();

// The line the checks print about their sound: "check sound: silent: ...; N render buffers made silent so far", "check sound:
// real ..." or "check sound: NOT silent: <why>"; empty when SilenceChecks was not called (the live check, the viewer).
std::string CheckSoundLine();

} // namespace yavcu
