// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sound_device.h"
#include <algorithm>

namespace yavcu {

SoundDevice ResolveSoundDevice(const std::vector<std::string> &listed_ids, const std::string &saved_id,
			       const std::string &saved_name)
{
	const bool present = saved_id == "default" ||
			     std::find(listed_ids.begin(), listed_ids.end(), saved_id) != listed_ids.end();
	if (present && !saved_id.empty())
		return {saved_id, saved_name};
	return {"default", "Default"};
}

} // namespace yavcu
