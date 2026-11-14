// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sound_device.h"

namespace yavcu {

SoundDevice ResolveSoundDevice(const std::vector<SoundDevice> &listed, const std::string &saved_id)
{
	if (saved_id != "default" && !saved_id.empty()) {
		for (const SoundDevice &device : listed) {
			// libobs rejects an empty name, so a listed device without one counts as missing.
			if (device.id == saved_id && !device.name.empty())
				return device;
		}
	}
	return {"default", "Default"};
}

} // namespace yavcu
