// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/capture_choice.h"
#include <string>
#include <vector>
#include "core/capture_defaults.h"
#include "core/settings.h"
#include "engine/engine.h"

using namespace yavcu;

bool ChooseFirstCapture(Engine &engine, const QString &device_text, Settings *settings)
{
	// Disabled entries are the configured but unsupported ones: never pick them.
	const ListItem *device = nullptr;
	const CaptureOptions all = engine.captureOptions({});
	for (const ListItem &d : all.devices) {
		if (d.disabled)
			continue;
		if (device_text.isEmpty() || QString::fromStdString(d.label).contains(device_text, Qt::CaseInsensitive)) {
			device = &d;
			break;
		}
	}
	if (!device)
		return false;

	CaptureConfig config;
	config.device_id = device->value;
	std::vector<std::string> resolutions;
	for (const ListItem &r : engine.captureOptions(config).resolutions)
		if (!r.disabled)
			resolutions.push_back(r.value);
	config.resolution = PickDefaultResolution(resolutions);
	std::vector<int64_t> intervals;
	if (!config.resolution.empty())
		for (const ListItem &r : engine.captureOptions(config).frame_intervals)
			if (!r.disabled)
				intervals.push_back(r.int_value);
	if (intervals.empty()) {
		engine.log("No enabled frame rate for " + (config.resolution.empty() ? std::string("any size") : config.resolution) +
			   " on " + device->label + "; using the device default.");
		config.resolution.clear();
	}

	settings->device_id = QString::fromStdString(config.device_id);
	settings->device_name = QString::fromStdString(device->label);
	settings->resolution = QString::fromStdString(config.resolution);
	settings->frame_interval = PickDefaultInterval(intervals);
	// The rest of the capture fields: what a first start asks for.
	settings->video_format = 0;
	settings->use_custom_audio = false;
	settings->audio_device_id.clear();
	return true;
}
