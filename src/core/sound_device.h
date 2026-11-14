// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace yavcu {

struct SoundDevice {
	std::string id;
	std::string name;
};

// The sound output device to use at start-up: the listed device with the saved id, with its listed
// name (libobs rejects an empty name, so the saved name is not used); otherwise, also for the id
// "default", "default" with the name "Default".
SoundDevice ResolveSoundDevice(const std::vector<SoundDevice> &listed, const std::string &saved_id);

} // namespace yavcu
