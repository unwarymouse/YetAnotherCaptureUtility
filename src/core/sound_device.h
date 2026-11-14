// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace yavcu {

struct SoundDevice {
	std::string id;
	std::string name;
};

// The sound output device to use at start-up: the saved one when it is "default" or still among the
// listed device ids, otherwise "default" with the name "Default".
SoundDevice ResolveSoundDevice(const std::vector<std::string> &listed_ids, const std::string &saved_id,
			       const std::string &saved_name);

} // namespace yavcu
