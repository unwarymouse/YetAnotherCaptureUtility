// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <utility>
#include <vector>
#include "core/plugin_list.h"

using namespace yavcu;

namespace {
PluginCandidate C(const char *name, PluginOrigin origin)
{
	return {name, std::string("C:/p/") + name + ".dll", std::string("C:/p/") + name + "/data", origin};
}
} // namespace

TEST(plugin_list_obs_names)
{
	CHECK(IsObsPluginName("win-capture"));
	CHECK(IsObsPluginName("OBS-Browser"));
	CHECK(IsObsPluginName("frontend-tools"));
	CHECK(IsObsPluginName("enc-amf"));
	CHECK(!IsObsPluginName("obs-shaderfilter"));
	CHECK(!IsObsPluginName("yavcu-test-ok"));
	CHECK_EQ(UsedObsPlugins().size(), (size_t)11); // plan 27 added the encoder plugins
	for (const std::string &name : UsedObsPlugins())
		CHECK(IsObsPluginName(name));
}

TEST(plugin_list_states_in_order)
{
	const std::vector<PluginCandidate> found = {
		C("move-transition", PluginOrigin::ProgramData), C("obs-shaderfilter", PluginOrigin::ProgramData),
		C("crashy", PluginOrigin::ProgramData),          C("win-capture", PluginOrigin::ObsInstall),
		C("obs-browser", PluginOrigin::ProgramData),     C("Move-Transition", PluginOrigin::ObsInstall),
		C("old-plugin", PluginOrigin::ObsInstall)};
	const std::vector<PluginRow> rows = DecidePlugins(found, {"OBS-SHADERFILTER"}, {"crashy"});
	CHECK_EQ(rows.size(), (size_t)6); // win-capture from the installed OBS's folder is OBS's own copy: not listed
	if (rows.size() != 6)
		return;
	CHECK(rows[0].plugin.name == "move-transition" && rows[0].state == PluginState::Load);
	CHECK(rows[1].plugin.name == "obs-shaderfilter" && rows[1].state == PluginState::TurnedOff);
	CHECK(rows[2].plugin.name == "crashy" && rows[2].state == PluginState::Crashed);
	CHECK(rows[3].plugin.name == "obs-browser" && rows[3].state == PluginState::Duplicate);
	CHECK(rows[4].plugin.name == "Move-Transition" && rows[4].state == PluginState::Duplicate);
	CHECK(rows[5].plugin.name == "old-plugin" && rows[5].state == PluginState::Load);
	CHECK(rows[5].plugin.bin_path == "C:/p/old-plugin.dll" && rows[5].plugin.data_path == "C:/p/old-plugin/data");
}

TEST(plugin_list_first_of_a_name_takes_it_whatever_its_state)
{
	const std::vector<PluginRow> rows = DecidePlugins(
		{C("dup", PluginOrigin::ProgramData), C("dup", PluginOrigin::ObsInstall)}, {"dup"}, {});
	CHECK(rows.size() == 2 && rows[0].state == PluginState::TurnedOff && rows[1].state == PluginState::Duplicate);
}

TEST(plugin_list_crashed_wins_over_off)
{
	const std::vector<PluginRow> rows = DecidePlugins({C("x", PluginOrigin::ProgramData)}, {"x"}, {"X"});
	CHECK(rows.size() == 1 && rows[0].state == PluginState::Crashed);
}

TEST(plugin_list_check_folder_is_like_programdata)
{
	const std::vector<PluginRow> rows = DecidePlugins(
		{C("win-dshow", PluginOrigin::CheckFolder), C("yavcu-test-ok", PluginOrigin::CheckFolder)}, {}, {});
	CHECK(rows.size() == 2 && rows[0].state == PluginState::Duplicate && rows[1].state == PluginState::Load);
}

TEST(plugin_list_ticks_shown)
{
	PluginRow obs;
	obs.plugin = C("win-dshow", PluginOrigin::Obs);
	obs.state = PluginState::Loaded;
	PluginRow dup;
	dup.plugin = C("dup", PluginOrigin::ProgramData);
	dup.state = PluginState::Duplicate;
	PluginRow third;
	third.plugin = C("x", PluginOrigin::ObsInstall);
	third.state = PluginState::Crashed;
	CHECK(!obs.third_party() && !obs.has_tick());
	CHECK(dup.third_party() && !dup.has_tick());
	CHECK(third.third_party() && third.has_tick());
	third.state = PluginState::TurnedOff;
	CHECK(third.has_tick());
	third.state = PluginState::Load;
	CHECK(third.has_tick());
}

TEST(plugin_list_marker)
{
	const std::string text = PluginMarkerText(C("crashy", PluginOrigin::ProgramData));
	CHECK(text == "crashy\nC:/p/crashy.dll\n");
	CHECK(PluginMarkerName(text) == "crashy");
	CHECK(PluginMarkerName("crashy\r\nC:/p/crashy.dll\r\n") == "crashy");
	CHECK(PluginMarkerName("  crashy  ") == "crashy");
	CHECK(PluginMarkerName(" \nC:/p/x.dll\n").empty());
	CHECK(PluginMarkerName("").empty());
}

TEST(plugin_list_state_texts)
{
	PluginRow row;
	row.plugin = C("x", PluginOrigin::ProgramData);
	auto text = [&](PluginState state, PluginFailure failure = PluginFailure::None) {
		row.state = state;
		row.failure = failure;
		return PluginStateText(row);
	};
	CHECK(text(PluginState::Loaded) == "loaded");
	CHECK(text(PluginState::TurnedOff) == "turned off");
	CHECK(text(PluginState::Crashed) == "closed the program while loading");
	CHECK(text(PluginState::Duplicate) == "not loaded: another plugin has the same name");
	CHECK(text(PluginState::ObsNotUsed) == "OBS's own, not used by this program");
	CHECK(text(PluginState::Load) == "not loaded yet");
	CHECK(text(PluginState::FailedToLoad) == "failed to load");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::OpenFailed) ==
	      "failed to load: the file, or a file it needs, could not be opened");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::NotAPlugin) == "failed to load: it is not an OBS plugin");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::NewerObs) == "failed to load: it was built for a newer OBS");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::Error) == "failed to load: libobs reported an error");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::StartFailed) == "failed to load: its start-up failed");
}

TEST(plugin_list_ticks_change_the_lists)
{
	std::vector<std::string> off = {"a", "c"};
	std::vector<std::string> crashed = {"d", "e"};
	ApplyPluginTicks({{"A", true}, {"b", false}, {"d", true}, {"e", false}, {"f", true}, {"c", false}}, &off, &crashed);
	CHECK(off == std::vector<std::string>({"c", "b"}));
	CHECK(crashed == std::vector<std::string>({"e"}));
}

TEST(plugin_list_ticks_keep_names_they_were_not_given)
{
	// Names in the lists that no row names (a plugin that is not found any more) stay, in place.
	std::vector<std::string> off = {"gone-off", "a"};
	std::vector<std::string> crashed = {"gone-crashed", "b"};
	ApplyPluginTicks({{"a", true}, {"c", false}}, &off, &crashed);
	CHECK(off == std::vector<std::string>({"gone-off", "c"}));
	CHECK(crashed == std::vector<std::string>({"gone-crashed", "b"}));
	ApplyPluginTicks({}, &off, &crashed);
	CHECK(off == std::vector<std::string>({"gone-off", "c"}));
	CHECK(crashed == std::vector<std::string>({"gone-crashed", "b"}));
}

TEST(plugin_list_unticked_crashed_stays_crashed_only)
{
	std::vector<std::string> off;
	std::vector<std::string> crashed = {"x"};
	ApplyPluginTicks({{"X", false}}, &off, &crashed);
	CHECK(off.empty());
	CHECK(crashed == std::vector<std::string>({"x"}));
}

TEST(plugin_list_name_in_both_lists)
{
	// Unticked, it stays in both (and is not added to off a second time); ticked, it leaves both.
	std::vector<std::string> off = {"x"};
	std::vector<std::string> crashed = {"x"};
	ApplyPluginTicks({{"x", false}}, &off, &crashed);
	CHECK(off == std::vector<std::string>({"x"}));
	CHECK(crashed == std::vector<std::string>({"x"}));
	ApplyPluginTicks({{"x", true}}, &off, &crashed);
	CHECK(off.empty());
	CHECK(crashed.empty());
}
