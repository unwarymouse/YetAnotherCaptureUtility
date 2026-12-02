// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/deinterlace.h"

namespace yavcu {
namespace {

struct ModeTexts {
	DeinterlaceMode mode;
	const char *ini;
	const char *name;
	const char *menu;
	const char *object;
	const char *tip;
};

const ModeTexts kModeTexts[] = {
	{DeinterlaceMode::Off, "off", "Off", "&Off", "deinterlaceOff", "No deinterlacing: the picture as the device sends it."},
	{DeinterlaceMode::Discard, "discard", "Discard", "&Discard", "deinterlaceDiscard",
	 "One field of each frame, its lines doubled: sharp, half the vertical detail."},
	{DeinterlaceMode::Retro, "retro", "Retro", "&Retro", "deinterlaceRetro",
	 "Each field as its own sharp picture, twice the frame rate: for old consoles."},
	{DeinterlaceMode::Blend, "blend", "Blend", "&Blend", "deinterlaceBlend", "The two fields of each frame blended into one picture."},
	{DeinterlaceMode::Blend2x, "blend_2x", "Blend 2x", "Blend &2x", "deinterlaceBlend2x",
	 "Each field blended with the one before it, twice the frame rate."},
	{DeinterlaceMode::Linear, "linear", "Linear", "&Linear", "deinterlaceLinear",
	 "One field of each frame, the missing lines filled in between its own."},
	{DeinterlaceMode::Linear2x, "linear_2x", "Linear 2x", "Li&near 2x", "deinterlaceLinear2x",
	 "Each field with its missing lines filled in, twice the frame rate."},
	{DeinterlaceMode::Yadif, "yadif", "Yadif", "&Yadif", "deinterlaceYadif",
	 "The missing lines filled in from both fields and their motion: smooth, for real interlaced video."},
	{DeinterlaceMode::Yadif2x, "yadif_2x", "Yadif 2x", "Yadi&f 2x", "deinterlaceYadif2x",
	 "Yadif with each field as its own picture, twice the frame rate."},
};

const ModeTexts &TextsOf(DeinterlaceMode mode)
{
	for (const ModeTexts &t : kModeTexts)
		if (t.mode == mode)
			return t;
	return kModeTexts[0];
}

} // namespace

const char *DeinterlaceIniValue(DeinterlaceMode mode)
{
	return TextsOf(mode).ini;
}

bool ParseDeinterlaceMode(const std::string &text, DeinterlaceMode *mode)
{
	for (const ModeTexts &t : kModeTexts) {
		if (text == t.ini) {
			*mode = t.mode;
			return true;
		}
	}
	return false;
}

const char *FieldOrderIniValue(FieldOrder order)
{
	return order == FieldOrder::Bottom ? "bottom" : "top";
}

bool ParseFieldOrder(const std::string &text, FieldOrder *order)
{
	for (const FieldOrder o : kFieldOrders) {
		if (text == FieldOrderIniValue(o)) {
			*order = o;
			return true;
		}
	}
	return false;
}

bool IsTwoFieldMode(DeinterlaceMode mode)
{
	return mode == DeinterlaceMode::Retro || mode == DeinterlaceMode::Blend2x || mode == DeinterlaceMode::Linear2x ||
	       mode == DeinterlaceMode::Yadif2x;
}

const char *DeinterlaceMenuTitle()
{
	return "&Deinterlacing";
}

const char *DeinterlaceMenuStatusTip()
{
	return "Turn an interlaced picture (480i, 576i) into whole pictures, as old consoles send over composite or S-Video. Capture "
	       "devices only.";
}

const char *DeinterlaceModeName(DeinterlaceMode mode)
{
	return TextsOf(mode).name;
}

const char *DeinterlaceMenuText(DeinterlaceMode mode)
{
	return TextsOf(mode).menu;
}

const char *DeinterlaceObjectName(DeinterlaceMode mode)
{
	return TextsOf(mode).object;
}

const char *DeinterlaceStatusTip(DeinterlaceMode mode)
{
	return TextsOf(mode).tip;
}

const char *FieldOrderMenuText(FieldOrder order)
{
	return order == FieldOrder::Bottom ? "Botto&m Field First" : "&Top Field First";
}

const char *FieldOrderObjectName(FieldOrder order)
{
	return order == FieldOrder::Bottom ? "fieldOrderBottom" : "fieldOrderTop";
}

const char *FieldOrderStatusTip(FieldOrder order)
{
	return order == FieldOrder::Bottom ? "The other field comes first in time: try it when motion judders."
					   : "The field with the first line comes first in time, as with most capture devices.";
}

std::string DeinterlaceMessage(DeinterlaceMode mode)
{
	return std::string("Deinterlacing: ") + DeinterlaceModeName(mode);
}

std::string FieldOrderMessage(FieldOrder order)
{
	return order == FieldOrder::Bottom ? "Field order: bottom first" : "Field order: top first";
}

const char *DeinterlaceNoticeTitle()
{
	return "Deinterlacing";
}

const char *DeinterlaceNoticeText()
{
	return "Deinterlacing is for a capture device that sends an interlaced picture (480i or 576i), as old consoles do over "
	       "composite or S-Video. On a progressive picture it lowers the detail. The 2x modes show each field as its own picture, "
	       "so 30 frames a second become 60. This message is shown once.";
}

} // namespace yavcu
