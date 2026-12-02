// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/filter_rules.h"

using namespace yavcu;

TEST(filter_names_unique)
{
	CHECK(UniqueFilterName("Color Correction", {}) == "Color Correction");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction"}) == "Color Correction 2");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction", "Color Correction 2"}) == "Color Correction 3");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction 2"}) == "Color Correction");
	CHECK(UniqueFilterName("  Sharpen ", {"Sharpen"}) == "Sharpen 2");
	CHECK(UniqueFilterName("", {}) == "Filter");
	CHECK(UniqueFilterName("Gain", {"gain"}) == "Gain");
	CHECK(TrimmedFilterName("  My Filter \t") == "My Filter");
	CHECK(TrimmedFilterName(" \n ").empty());
	CHECK(FilterNameTaken({"A", "B"}, "B") && !FilterNameTaken({"A", "B"}, "b"));
}

TEST(filter_types_listed_and_sorted)
{
	const uint32_t video = 1, audio = 2, async = 4, deprecated = 1u << 8, disabled = 1u << 10;
	CHECK(ListedFilterType(FilterKind::Video, "color_filter_v2", video));
	CHECK(!ListedFilterType(FilterKind::Audio, "color_filter_v2", video));
	CHECK(ListedFilterType(FilterKind::Audio, "noise_suppress_filter_v2", audio));
	CHECK(ListedFilterType(FilterKind::Video, "async_delay_filter", video | async));
	CHECK(ListedFilterType(FilterKind::Video, "both", video | audio) && ListedFilterType(FilterKind::Audio, "both", video | audio));
	CHECK(!ListedFilterType(FilterKind::Video, "color_filter", video | disabled));
	CHECK(!ListedFilterType(FilterKind::Video, "old_filter", video | deprecated));
	// The program's own types are never listed, whatever their flags.
	CHECK(!ListedFilterType(FilterKind::Video, "yavcu_frame_tap", video | async));
	CHECK(!ListedFilterType(FilterKind::Audio, "yavcu_sync_beep", audio));
	CHECK(!ListedFilterType(FilterKind::Video, "yavcu_filter_timer", video));
	std::vector<FilterType> types = {{"b", "sharpen"}, {"a", "Color Correction"}, {"c", "Sharpen"}, {"d", "crop/pad"}};
	SortFilterTypes(&types);
	CHECK(types.size() == 4 && types[0].id == "a" && types[1].id == "d" && types[2].id == "b" && types[3].id == "c");
}

TEST(filter_moves)
{
	size_t to = 9;
	CHECK(MovedPosition(3, 1, -1, &to) && to == 0);
	CHECK(MovedPosition(3, 1, 1, &to) && to == 2);
	CHECK(!MovedPosition(3, 0, -1, &to));
	CHECK(!MovedPosition(3, 2, 1, &to));
	CHECK(!MovedPosition(3, 3, -1, &to));
	CHECK(!MovedPosition(3, 1, 2, &to));
}

TEST(filter_chain_index_with_hidden_filters)
{
	// libobs's array for a source with the frame tap and the sync beep (added first, so at its end), then the video list
	// [v0, v1, v2] and the audio list [a0], each added at index 0: [a0, v2, v1, v0, beep, tap].
	ChainLayout layout;
	layout.video = {true, true, true};
	layout.audio = {true};
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 3);
	CHECK(ChainIndex(layout, FilterKind::Video, 1) == 2);
	CHECK(ChainIndex(layout, FilterKind::Video, 2) == 1);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == 0);
	// Never at or past the program's own filters (indexes 4 and 5 here), and never before the timer (outer) at index 0.
	layout.outer = 1;
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 4);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == 1);
	// A row that is not attached (not available, held back, or an audio filter on a source without sound) has no index and
	// takes no place: [v2, v0, tap].
	layout.outer = 0;
	layout.video = {true, false, true};
	layout.audio = {false};
	CHECK(ChainIndex(layout, FilterKind::Video, 1) == -1);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == -1);
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 1);
	CHECK(ChainIndex(layout, FilterKind::Video, 2) == 0);
	CHECK(ChainIndex(layout, FilterKind::Video, 3) == -1);
	// A move: [v0, v1] are attached as [v1, v0, tap]; after the rows are swapped, the moved filter (now row 0) belongs at index
	// 1, which the engine gives obs_source_filter_set_index; the other one follows into index 0 by itself.
	layout.video = {true, true};
	layout.audio = {};
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 1 && ChainIndex(layout, FilterKind::Video, 1) == 0);
}

TEST(filter_crashed_items)
{
	CHECK(CrashedFilterItem(FilterKind::Video, "Color Correction") == "video:Color Correction");
	CHECK(CrashedFilterItem(FilterKind::Audio, "Gain, loud 100%") == "audio:Gain%2C loud 100%25");
	FilterKind kind = FilterKind::Video;
	std::string name;
	CHECK(ParseCrashedFilterItem("audio:Gain%2C loud 100%25", &kind, &name) && kind == FilterKind::Audio &&
	      name == "Gain, loud 100%");
	CHECK(ParseCrashedFilterItem(" video: Sharpen ", &kind, &name) && kind == FilterKind::Video && name == "Sharpen");
	CHECK(!ParseCrashedFilterItem("Sharpen", &kind, &name));
	CHECK(!ParseCrashedFilterItem("picture:Sharpen", &kind, &name));
	CHECK(!ParseCrashedFilterItem("video:", &kind, &name));
	const std::vector<std::string> crashed = {"video:Crash Test", "audio:Gain%2C loud 100%25", "nonsense"};
	CHECK(IsFilterHeldBack(crashed, FilterKind::Video, "Crash Test"));
	CHECK(!IsFilterHeldBack(crashed, FilterKind::Audio, "Crash Test"));
	CHECK(IsFilterHeldBack(crashed, FilterKind::Audio, "Gain, loud 100%"));
	CHECK(WithoutCrashedFilter(crashed, FilterKind::Video, "Crash Test") ==
	      std::vector<std::string>({"audio:Gain%2C loud 100%25", "nonsense"}));
	CHECK(DecodeFilterName("100%") == "100%" && DecodeFilterName("a%0Ab") == "a\nb" && DecodeFilterName("%zz") == "%zz");
	CHECK(EncodeFilterName("a\r\nb") == "a%0D%0Ab");
	// A space of any kind (or any other non-ASCII character) at either end is encoded whole: the settings file trims them.
	CHECK(EncodeFilterName("Blur\xC2\xA0") == "Blur%C2%A0");         // a no-break space
	CHECK(EncodeFilterName("Blur\xE3\x80\x80") == "Blur%E3%80%80"); // an ideographic space
	CHECK(EncodeFilterName("\xE3\x80\x80" "Blur") == "%E3%80%80Blur");
	CHECK(EncodeFilterName(" a b\t") == "%20a b%09");
	CHECK(EncodeFilterName("a\xC3\xA9" "b") == "a\xC3\xA9" "b"); // inside the name: kept as it is
	CHECK(EncodeFilterName("\xC3\xA9") == "%C3%A9");
	CHECK(EncodeFilterName("").empty());
	for (const char *n : {"Blur\xC2\xA0", "\xE3\x80\x80" "Blur\xE3\x80\x80", " x ", "\xC3\xA9", "a"})
		CHECK(DecodeFilterName(EncodeFilterName(n)) == n);
	{
		FilterKind k = FilterKind::Video;
		std::string n;
		CHECK(ParseCrashedFilterItem(CrashedFilterItem(FilterKind::Video, "Blur\xC2\xA0"), &k, &n) && n == "Blur\xC2\xA0");
	}
}

TEST(filter_marker_steps)
{
	FilterMarker m;
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Video;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	CHECK(FilterMarkerText(m) == "set up\nvideo\nCrash Test\nyavcu_test_crash_filter\n");
	FilterMarker back;
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::SetUp && back.kind == FilterKind::Video &&
	      back.name == "Crash Test" && back.type_id == "yavcu_test_crash_filter");
	m.step = FilterStep::Add;
	m.kind = FilterKind::Audio;
	m.name = "Noise, 2";
	m.type_id = "noise_suppress_filter_v2";
	CHECK(FilterMarkerText(m) == "add\naudio\nNoise%2C 2\nnoise_suppress_filter_v2\n");
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::Add && back.kind == FilterKind::Audio &&
	      back.name == "Noise, 2" && back.type_id == "noise_suppress_filter_v2");
	m.step = FilterStep::Change;
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::Change);
	CHECK(ParseFilterMarker("change\r\nvideo\r\nSharpen\r\nsharpness_filter_v2\r\n", &back) && back.name == "Sharpen" &&
	      back.type_id == "sharpness_filter_v2");
	CHECK(!ParseFilterMarker("", &back));
	CHECK(!ParseFilterMarker("set up\nvideo\nSharpen\n", &back));
	CHECK(!ParseFilterMarker("crashed\nvideo\nSharpen\nsharpness_filter_v2\n", &back));
	CHECK(!ParseFilterMarker("set up\nvideo\n \nsharpness_filter_v2\n", &back));
}

TEST(filter_decision_at_start)
{
	FilterMarker m;
	m.kind = FilterKind::Video;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	m.step = FilterStep::SetUp;
	CHECK(HeldBackItem(m) == "video:Crash Test"); // held back
	m.step = FilterStep::Add;
	CHECK(HeldBackItem(m).empty()); // it was never written to filters.json: nothing to hold back
	m.step = FilterStep::Change;
	CHECK(HeldBackItem(m).empty()); // the file holds the settings from before the change
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Audio;
	m.name = "Gain, loud";
	CHECK(HeldBackItem(m) == "audio:Gain%2C loud");
}

TEST(filter_texts)
{
	FilterRow row;
	row.name = "Sharpen";
	CHECK(FilterRowText(row) == "Sharpen");
	row.state = FilterState::NotAvailable;
	CHECK(FilterRowText(row) == "Sharpen (not available)");
	row.state = FilterState::HeldBack;
	CHECK(FilterRowText(row) == "Sharpen (closed the program while starting)");
	CHECK(FilterStateName(FilterState::Ready) == "ready" && FilterStateName(FilterState::NotAvailable) == "not available" &&
	      FilterStateName(FilterState::HeldBack) == "held back");
	CHECK(std::string(FilterKindName(FilterKind::Audio)) == "audio" && std::string(FilterStepName(FilterStep::SetUp)) == "set up");
	FilterMarker m;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Video;
	CHECK(FilterCrashNoticeText(m, "YAVCU test crash filter") ==
	      "The filter Crash Test closed the program while it was being set up, so it is not used. Its settings are kept. "
	      "Video > Filters... can try it again.");
	m.kind = FilterKind::Audio;
	CHECK(FilterCrashNoticeText(m, "x").find("Audio > Filters... can try it again.") != std::string::npos);
	m.step = FilterStep::Add;
	CHECK(FilterCrashNoticeText(m, "YAVCU test crash filter") ==
	      "The filter type YAVCU test crash filter closed the program while it was added.");
	CHECK(FilterCrashNoticeText(m, "") == "The filter type yavcu_test_crash_filter closed the program while it was added.");
	m.step = FilterStep::Change;
	CHECK(FilterCrashNoticeText(m, "x") == "The filter Crash Test closed the program when its settings were changed. The "
					      "settings from before the change are kept.");
	CHECK(FilterCrashNoticeTitle(FilterStep::SetUp) == "Filter not used" && FilterCrashNoticeTitle(FilterStep::Add) == "Filter not added" &&
	      FilterCrashNoticeTitle(FilterStep::Change) == "Filter settings not changed");
	CHECK(FilterFileNoticeTitle() == "Filters not loaded");
	CHECK(FilterFileNoticeText(true) ==
	      "The file filters.json could not be read, so the program starts without filters. It is kept as filters.bad.json.");
	CHECK(FilterFileNoticeText(false) == "The file filters.json could not be read, so the program starts without filters, and "
					     "filter changes are not saved in this session.");
}
