// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/sound_device.h"

using yavcu::ResolveSoundDevice;
using yavcu::SoundDevice;

TEST(sound_device_keeps_a_listed_device)
{
	const SoundDevice d = ResolveSoundDevice({"{0.0.0.00000000}.{aaa}", "{0.0.0.00000000}.{bbb}"},
						 "{0.0.0.00000000}.{bbb}", "Speakers");
	CHECK(d.id == "{0.0.0.00000000}.{bbb}");
	CHECK(d.name == "Speakers");
}

TEST(sound_device_keeps_default)
{
	const SoundDevice d = ResolveSoundDevice({"{0.0.0.00000000}.{aaa}"}, "default", "Default");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_for_a_missing_device)
{
	const SoundDevice d = ResolveSoundDevice({"{0.0.0.00000000}.{aaa}"}, "made-up-device-id", "Gone Speakers");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_with_no_device_listed)
{
	const SoundDevice d = ResolveSoundDevice({}, "{0.0.0.00000000}.{aaa}", "Speakers");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_for_an_empty_id)
{
	const SoundDevice d = ResolveSoundDevice({"{0.0.0.00000000}.{aaa}"}, "", "");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}
