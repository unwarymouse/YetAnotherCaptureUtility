// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Deinterlacing (plan 26): libobs's deinterlacing modes and the field order for a capture device's source, their yavcu.ini
// values and the window's texts. No libobs here: the engine maps them to obs_deinterlace_mode and obs_deinterlace_field_order.
#pragma once
#include <array>
#include <string>

namespace yavcu {

enum class DeinterlaceMode { Off, Discard, Retro, Blend, Blend2x, Linear, Linear2x, Yadif, Yadif2x };
enum class FieldOrder { Top, Bottom };

// Every mode and order, in the submenu's order.
inline constexpr std::array<DeinterlaceMode, 9> kDeinterlaceModes = {
	DeinterlaceMode::Off,	 DeinterlaceMode::Discard, DeinterlaceMode::Retro,	DeinterlaceMode::Blend, DeinterlaceMode::Blend2x,
	DeinterlaceMode::Linear, DeinterlaceMode::Linear2x, DeinterlaceMode::Yadif, DeinterlaceMode::Yadif2x};
inline constexpr std::array<FieldOrder, 2> kFieldOrders = {FieldOrder::Top, FieldOrder::Bottom};

// [capture] deinterlace: "off", "discard", "retro", "blend", "blend_2x", "linear", "linear_2x", "yadif", "yadif_2x".
const char *DeinterlaceIniValue(DeinterlaceMode mode);
// The ini value back; false, with *mode unchanged, for any other text (exact, lower case).
bool ParseDeinterlaceMode(const std::string &text, DeinterlaceMode *mode);
// [capture] deinterlace_field_order: "top", "bottom".
const char *FieldOrderIniValue(FieldOrder order);
// The ini value back; false, with *order unchanged, for any other text (exact, lower case).
bool ParseFieldOrder(const std::string &text, FieldOrder *order);

// Retro, Blend 2x, Linear 2x and Yadif 2x: each field is a picture of its own, at twice the frame rate.
bool IsTwoFieldMode(DeinterlaceMode mode);

// The window's texts (the spec's).
const char *DeinterlaceMenuTitle();     // "&Deinterlacing"
const char *DeinterlaceMenuStatusTip(); // the submenu's status tip
const char *DeinterlaceModeName(DeinterlaceMode mode);   // "Off", "Discard", ..., "Blend 2x"
const char *DeinterlaceMenuText(DeinterlaceMode mode);   // "&Off", ..., "Yadi&f 2x"
const char *DeinterlaceObjectName(DeinterlaceMode mode); // "deinterlaceOff", ..., "deinterlaceYadif2x"
const char *DeinterlaceStatusTip(DeinterlaceMode mode);
const char *FieldOrderMenuText(FieldOrder order);   // "&Top Field First", "Botto&m Field First"
const char *FieldOrderObjectName(FieldOrder order); // "fieldOrderTop", "fieldOrderBottom"
const char *FieldOrderStatusTip(FieldOrder order);
std::string DeinterlaceMessage(DeinterlaceMode mode); // "Deinterlacing: <mode name>"
std::string FieldOrderMessage(FieldOrder order);      // "Field order: top first", "Field order: bottom first"
const char *DeinterlaceNoticeTitle();                 // "Deinterlacing"
const char *DeinterlaceNoticeText();                  // the one-time notice, ending "This message is shown once."

} // namespace yavcu
