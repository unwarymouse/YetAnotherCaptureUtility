// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/sound_device.h"

using yavcu::ResolveSoundDevice;
using yavcu::SoundDevice;

TEST(sound_device_keeps_a_listed_device)
{
	const SoundDevice d = ResolveSoundDevice(
		{{"{0.0.0.00000000}.{aaa}", "Headphones"}, {"{0.0.0.00000000}.{bbb}", "Speakers"}},
		"{0.0.0.00000000}.{bbb}");
	CHECK(d.id == "{0.0.0.00000000}.{bbb}");
	CHECK(d.name == "Speakers");
}

TEST(sound_device_takes_the_listed_name_for_a_present_id)
{
	// A device renamed in Windows, or a saved name that was lost: the listed name is the current one.
	const SoundDevice d = ResolveSoundDevice({{"{0.0.0.00000000}.{aaa}", "Speakers (USB)"}},
						 "{0.0.0.00000000}.{aaa}");
	CHECK(d.id == "{0.0.0.00000000}.{aaa}");
	CHECK(d.name == "Speakers (USB)");
}

TEST(sound_device_keeps_default)
{
	const SoundDevice d = ResolveSoundDevice({{"{0.0.0.00000000}.{aaa}", "Speakers"}}, "default");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_for_a_missing_device)
{
	const SoundDevice d = ResolveSoundDevice({{"{0.0.0.00000000}.{aaa}", "Speakers"}}, "made-up-device-id");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_with_no_device_listed)
{
	const SoundDevice d = ResolveSoundDevice({}, "{0.0.0.00000000}.{aaa}");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_falls_back_to_default_for_an_empty_id)
{
	const SoundDevice d = ResolveSoundDevice({{"{0.0.0.00000000}.{aaa}", "Speakers"}}, "");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}

TEST(sound_device_treats_a_listed_id_without_a_name_as_missing)
{
	const SoundDevice d = ResolveSoundDevice({{"{0.0.0.00000000}.{aaa}", ""}}, "{0.0.0.00000000}.{aaa}");
	CHECK(d.id == "default");
	CHECK(d.name == "Default");
}
