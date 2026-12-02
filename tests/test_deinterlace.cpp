// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/deinterlace.h"
#include <set>
#include <string>

using yavcu::DeinterlaceMode;
using yavcu::FieldOrder;

namespace {

// The letter after the first single '&', lower case; 0 without one.
char AccessKeyOf(const std::string &text)
{
	for (size_t i = 0; i + 1 < text.size(); ++i) {
		if (text[i] != '&')
			continue;
		if (text[i + 1] == '&') {
			++i;
			continue;
		}
		const char c = text[i + 1];
		return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
	}
	return 0;
}

} // namespace

TEST(deinterlace_ini_values_read_back)
{
	const char *expected[] = {"off", "discard", "retro", "blend", "blend_2x", "linear", "linear_2x", "yadif", "yadif_2x"};
	size_t i = 0;
	for (const DeinterlaceMode mode : yavcu::kDeinterlaceModes) {
		CHECK_EQ(std::string(yavcu::DeinterlaceIniValue(mode)), std::string(expected[i++]));
		DeinterlaceMode back = DeinterlaceMode::Off;
		CHECK(yavcu::ParseDeinterlaceMode(yavcu::DeinterlaceIniValue(mode), &back) && back == mode);
	}
	DeinterlaceMode kept = DeinterlaceMode::Yadif;
	CHECK(!yavcu::ParseDeinterlaceMode("Retro", &kept) && kept == DeinterlaceMode::Yadif); // exact, lower case
	CHECK(!yavcu::ParseDeinterlaceMode("", &kept) && kept == DeinterlaceMode::Yadif);
	CHECK(!yavcu::ParseDeinterlaceMode("blend2x", &kept) && kept == DeinterlaceMode::Yadif);
}

TEST(deinterlace_field_orders_read_back)
{
	CHECK_EQ(std::string(yavcu::FieldOrderIniValue(FieldOrder::Top)), std::string("top"));
	CHECK_EQ(std::string(yavcu::FieldOrderIniValue(FieldOrder::Bottom)), std::string("bottom"));
	for (const FieldOrder order : yavcu::kFieldOrders) {
		FieldOrder back = order == FieldOrder::Top ? FieldOrder::Bottom : FieldOrder::Top;
		CHECK(yavcu::ParseFieldOrder(yavcu::FieldOrderIniValue(order), &back) && back == order);
	}
	FieldOrder kept = FieldOrder::Bottom;
	CHECK(!yavcu::ParseFieldOrder("middle", &kept) && kept == FieldOrder::Bottom);
}

TEST(deinterlace_two_field_modes_are_the_2x_ones_and_retro)
{
	std::set<DeinterlaceMode> two;
	for (const DeinterlaceMode mode : yavcu::kDeinterlaceModes)
		if (yavcu::IsTwoFieldMode(mode))
			two.insert(mode);
	CHECK(two == std::set<DeinterlaceMode>({DeinterlaceMode::Retro, DeinterlaceMode::Blend2x, DeinterlaceMode::Linear2x,
						 DeinterlaceMode::Yadif2x}));
}

TEST(deinterlace_texts_are_the_specs)
{
	CHECK_EQ(std::string(yavcu::DeinterlaceMenuTitle()), std::string("&Deinterlacing"));
	CHECK_EQ(std::string(yavcu::DeinterlaceMenuText(DeinterlaceMode::Retro)), std::string("&Retro"));
	CHECK_EQ(std::string(yavcu::DeinterlaceMenuText(DeinterlaceMode::Yadif2x)), std::string("Yadi&f 2x"));
	CHECK_EQ(std::string(yavcu::DeinterlaceObjectName(DeinterlaceMode::Linear2x)), std::string("deinterlaceLinear2x"));
	CHECK_EQ(std::string(yavcu::DeinterlaceStatusTip(DeinterlaceMode::Retro)),
		 std::string("Each field as its own sharp picture, twice the frame rate: for old consoles."));
	CHECK_EQ(std::string(yavcu::FieldOrderMenuText(FieldOrder::Bottom)), std::string("Botto&m Field First"));
	CHECK_EQ(std::string(yavcu::FieldOrderObjectName(FieldOrder::Top)), std::string("fieldOrderTop"));
	CHECK_EQ(yavcu::DeinterlaceMessage(DeinterlaceMode::Blend2x), std::string("Deinterlacing: Blend 2x"));
	CHECK_EQ(yavcu::DeinterlaceMessage(DeinterlaceMode::Off), std::string("Deinterlacing: Off"));
	CHECK_EQ(yavcu::FieldOrderMessage(FieldOrder::Bottom), std::string("Field order: bottom first"));
	CHECK_EQ(std::string(yavcu::DeinterlaceNoticeTitle()), std::string("Deinterlacing"));
	CHECK(std::string(yavcu::DeinterlaceNoticeText()).find("This message is shown once.") != std::string::npos);
}

TEST(deinterlace_submenu_access_keys_are_unique)
{
	std::set<char> keys;
	size_t entries = 0;
	for (const DeinterlaceMode mode : yavcu::kDeinterlaceModes) {
		keys.insert(AccessKeyOf(yavcu::DeinterlaceMenuText(mode)));
		++entries;
	}
	for (const FieldOrder order : yavcu::kFieldOrders) {
		keys.insert(AccessKeyOf(yavcu::FieldOrderMenuText(order)));
		++entries;
	}
	CHECK(entries == 11 && keys.size() == 11 && !keys.count(0));
}
