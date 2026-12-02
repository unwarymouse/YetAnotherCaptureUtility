# Deinterlacing Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Deinterlacing: libobs's eight deinterlacing modes and the field order on the capture device's source (and the test pattern), saved in `yavcu.ini` as profile keys, with the frame tap handing on both fields of a two-field mode (Retro, Blend 2x, Linear 2x, Yadif 2x) as pictures of their own at the field's own time, so an NES's 480i picture becomes 60 sharp pictures a second.

**Architecture:** A pure `core/deinterlace.{h,cpp}` holds the modes, the field orders, their `yavcu.ini` values and every text. `Settings` gains three `[capture]` keys. `Engine::setDeinterlace` applies `obs_source_set_deinterlace_mode` and `obs_source_set_deinterlace_field_order` to a capture device's or the test pattern's source (never to window, display or game capture) and tells the frame tap whether two fields are on. The frame tap skips the frame libobs passes as a pair's previous picture (`obs_source_frame::prev_frame`), and in a two-field mode takes the canvas at each later frame of the canvas, compares it with the last frame handed on (Task 2b's comparison of plan 21) and publishes the change, the second field, at the source frame's time plus half its interval. The window's part is `ui/main_window_deinterlace.cpp`.

**Tech Stack:** C++20, MSVC, Qt 6 (`QMenu`, `QActionGroup`, `QMessageBox`), libobs 33 (`obs_source_set_deinterlace_mode`, `obs_source_frame::prev_frame`), Direct3D 11 (the check's ring reader), `tests/check.h`, the engine check, the ui check.

**Spec:** `docs/superpowers/specs/2026-12-02-deinterlacing-design.md` (binding; approved by the owner on 2026-12-02). Decisions this plan adds:

1. **The files.** `src/core/deinterlace.{h,cpp}` (pure, `tests/test_deinterlace.cpp`); `src/ui/main_window_deinterlace.cpp` (MainWindow's part, as the other `main_window_*.cpp` files); the engine check's `tests/engine_check_deinterlace.{h,cpp}`; the ui check's section `src/app/ui_check_deinterlace.cpp`.
2. **Where the engine applies it.** `Engine::Impl::applyDeinterlace()` runs after a capture device's source is made (`setCapture`, Card), after the test pattern's (`setTestPattern`, once `kind` is Card), and from `Engine::setDeinterlace` on the current source. `clearSource` turns the tap's two fields off. A window, display or game source is never given a mode, and `setDeinterlace` while one runs only stores the choice.
3. **The second field's time.** `field_ts = t + interval / 2`, where `t` is the source frame's capture time and `interval` is `t` minus the capture time of the frame before it. That earlier frame is libobs's previous picture of the pair when `TapFilterVideo` saw one in this tick, else the last source frame picked up. When that difference is 0 or 100 ms or more, `interval` is `GapEstimator::interval()` instead. With no interval at all, no second field is taken for that frame. This mirrors libobs's `deinterlace_half_duration`.
4. **Field pickups.** Made in `OnMainRendered` only when two fields are on, the source is not one that draws itself, every source pickup has been handled (`seen_serial == sent_serial`), a second field is due for the current epoch (`field_ts != 0`, `field_epoch == epoch`), the comparison's shader exists, and the queue and the pending list have room (`queue.size() + pending_count < FrameQueue::kCapacity` and `pending_count < kMaxPending`). So a field pickup never displaces a frame and never counts a skip. A field pickup is always compared. When its comparison cannot be issued (or `pending_lost` is set) it is not appended: it counts as unchanged, and no further field pickup is made for that source frame (`field_ts = 0`). A published field picture ends the field pickups for its frame. A source frame issued uncompared clears `pending_lost` (today only a source that draws itself clears it), so a card's second fields resume after a lost pending frame.
5. **The checks' counter.** `FrameTap::secondFieldsForCheck()`: the second-field pictures published so far.
6. **The check-only switches.** `MainWindow::setInterlacedPatternForCheck(bool)` (the window's test pattern weaves two fields) and `MainWindow::setDeinterlaceNoticeShownForCheck(bool)`; `Engine::deinterlaceForCheck(DeinterlaceMode *, FieldOrder *)` reads the current source's libobs mode and order back.
7. **The submenu's place.** It comes after Preferred GPU and before Crop... in the main window's Video menu. The Video menu check's expected list grows by `Deinterlacing`.

## Global Constraints

- Branch `plan-26-deinterlacing` from `master` (Task 1); never commit to or switch to `master`. Stage files by name (`git add <path> ...`), never `git add -A` or `git add .`: the untracked `shaders/` folder at the repository's root holds third-party shaders and is never committed.
- Windows 10, MSVC, no warnings (`/W4`), LF, SPDX header (`GPL-2.0-or-later`) on new files; comments in full sentences. Nothing under `obs-studio/` is touched.
- Exact texts (the spec's): the submenu `&Deinterlacing` (object name `deinterlaceMenu`), its status tip `Turn an interlaced picture (480i, 576i) into whole pictures, as old consoles send over composite or S-Video. Capture devices only.`; the entries and object names `&Off` `deinterlaceOff`, `&Discard` `deinterlaceDiscard`, `&Retro` `deinterlaceRetro`, `&Blend` `deinterlaceBlend`, `Blend &2x` `deinterlaceBlend2x`, `&Linear` `deinterlaceLinear`, `Li&near 2x` `deinterlaceLinear2x`, `&Yadif` `deinterlaceYadif`, `Yadi&f 2x` `deinterlaceYadif2x`, a separator, `&Top Field First` `fieldOrderTop`, `Botto&m Field First` `fieldOrderBottom`; their status tips as in the spec; the messages `Deinterlacing: <mode>` and `Field order: top first` / `Field order: bottom first`; the notice title `Deinterlacing` and its text; the keys `[capture] deinterlace`, `deinterlace_field_order`, `deinterlace_notice_shown` with their values.
- The one-time notice follows the owner's rule: a box once, posted and waiting like the other notices, belonging to the active window (`noticeParent()`), recorded instead of opened in a check's window. No screen reader announcement is sent.
- Checks never write the user's real `yavcu.ini`, `filters.json` or profiles. They stay silent and in the background: no `activateWindow`, `raise` or `SetForegroundWindow`, no modal box in a check's window. Every entry keeps its guard line `no window of the check became the foreground window`.
- Implementers never run `run.bat`, the live check, the first-run check or the normal viewer. They never touch the user's settings, filters, profiles, shaders, markers or shader caches.
- One build at a time (never two `build.bat`, `cmake --build` or `ctest` at once).
- Do not weaken or remove a check. The Video menu's expected list growing by Deinterlacing is an update. The known flaky lines can be noted rather than chased (rerun once, report both): `engine`'s sound line ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, which fails on every run on this PC); in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line.
- Time: `engine` takes about 63 s against ctest's 120 s; its new sections may add at most 30 s together (print each section's duration). The ui check takes about 295 s against 360 s; its new section may add at most 15 s. The unit tests at most 2 s more.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- Commands: `.\build.bat` (configure, build, the nine entries); build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure` with the entries `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`. A changed `CMakeLists.txt` needs the configure step: run `.\build.bat` once, or `. .\scripts\env.ps1; & $CMake -S . -B build\app` before the build-only command.

---

### Task 1: The modes, the field orders, their texts and the three settings

**Files:** Create `src/core/deinterlace.h`, `src/core/deinterlace.cpp`, `tests/test_deinterlace.cpp`. Modify `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `tests/test_profiles.cpp`, `src/CMakeLists.txt` (the `yavcu_core` list, after `core/foreground_guard.h core/foreground_guard.cpp`), `tests/CMakeLists.txt` (after `test_window_match.cpp`).

**Produces:** in `core/deinterlace.h`, namespace `yavcu`: `enum class DeinterlaceMode { Off, Discard, Retro, Blend, Blend2x, Linear, Linear2x, Yadif, Yadif2x }`, `enum class FieldOrder { Top, Bottom }`, `kDeinterlaceModes`, `kFieldOrders`, `DeinterlaceIniValue`, `ParseDeinterlaceMode`, `FieldOrderIniValue`, `ParseFieldOrder`, `IsTwoFieldMode`, `DeinterlaceModeName`, `DeinterlaceMenuText`, `DeinterlaceObjectName`, `DeinterlaceStatusTip`, `FieldOrderMenuText`, `FieldOrderObjectName`, `FieldOrderStatusTip`, `DeinterlaceMessage`, `FieldOrderMessage`, `DeinterlaceMenuTitle`, `DeinterlaceMenuStatusTip`, `DeinterlaceNoticeTitle`, `DeinterlaceNoticeText`. `Settings::deinterlace` (`DeinterlaceMode`), `Settings::field_order` (`FieldOrder`), `Settings::deinterlace_notice_shown` (`bool`).

- [ ] **Step 1:** `git switch -c plan-26-deinterlacing`.

- [ ] **Step 2: The failing unit tests.** Create `tests/test_deinterlace.cpp`:

```cpp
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
```

Add to `tests/test_settings.cpp`, at its end, in the file's style:

```cpp
TEST(settings_deinterlace_defaults_and_round_trip)
{
	const Settings defaults;
	CHECK(defaults.deinterlace == yavcu::DeinterlaceMode::Off && defaults.field_order == yavcu::FieldOrder::Top &&
	      !defaults.deinterlace_notice_shown);
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.deinterlace = yavcu::DeinterlaceMode::Yadif2x;
	s.field_order = yavcu::FieldOrder::Bottom;
	s.deinterlace_notice_shown = true;
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\ndeinterlace=yadif_2x\n") && text.contains("\ndeinterlace_field_order=bottom\n") &&
	      text.contains("\ndeinterlace_notice_shown=true\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	CHECK(text.contains("deinterlace (Video > Deinterlacing, capture devices only):")); // the header comment names the keys
}

TEST(settings_deinterlace_unknown_values_warn)
{
	QStringList warnings;
	const Settings s = SettingsFromText("[capture]\ndeinterlace=sideways\ndeinterlace_field_order=middle\n", &warnings);
	CHECK(s.deinterlace == yavcu::DeinterlaceMode::Off && s.field_order == yavcu::FieldOrder::Top);
	CHECK_EQ(warnings.size(), 2);
}
```

Add to `tests/test_profiles.cpp`, at its end:

```cpp
TEST(profiles_keep_the_deinterlacing_but_not_its_notice)
{
	CHECK(!yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace")));
	CHECK(!yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace_field_order")));
	CHECK(yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace_notice_shown")));
	yavcu::Settings s;
	s.deinterlace = yavcu::DeinterlaceMode::Retro;
	s.deinterlace_notice_shown = true;
	const QByteArray profile = yavcu::ProfileText(yavcu::SettingsText(s));
	CHECK(profile.contains("\ndeinterlace=retro\n") && !profile.contains("deinterlace_notice_shown"));
}
```

Add `test_deinterlace.cpp` to `tests/CMakeLists.txt` after `test_window_match.cpp` (the list's closing parenthesis moves to it).

- [ ] **Step 3: Run them to see them fail.** `.\build.bat` stops at the build: `core/deinterlace.h` does not exist.

- [ ] **Step 4: `src/core/deinterlace.h`:**

```cpp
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
```

- [ ] **Step 5: `src/core/deinterlace.cpp`:**

```cpp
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
```

Add `core/deinterlace.h core/deinterlace.cpp` to the `yavcu_core` list in `src/CMakeLists.txt`, after `core/foreground_guard.h core/foreground_guard.cpp` (the list's closing parenthesis moves to it).

- [ ] **Step 6: The settings.** In `src/core/settings.h`, add `#include "core/deinterlace.h"` with the other core includes, and after `bool game_anticheat = true;`:

```cpp
	// Video > Deinterlacing (plan 26, core/deinterlace.h): libobs's deinterlacing of a capture device's picture, its field order,
	// and the one-time notice (this PC's own, as every *_notice_shown key).
	DeinterlaceMode deinterlace = DeinterlaceMode::Off;
	FieldOrder field_order = FieldOrder::Top;
	bool deinterlace_notice_shown = false;
```

In `src/core/settings.cpp`:
  - `SettingsText`: in the header comment, replace `"window above). game_anticheat: true or false.\n"` with `"window above). game_anticheat: true or false. deinterlace (Video > Deinterlacing, capture devices only): off, discard, retro, blend, blend_2x, linear, linear_2x, yadif or yadif_2x. deinterlace_field_order: top or bottom. deinterlace_notice_shown: true or false.\n"`. After `put("game_anticheat", yes(s.game_anticheat));`:

```cpp
	put("deinterlace", QString::fromLatin1(DeinterlaceIniValue(s.deinterlace)));
	put("deinterlace_field_order", QString::fromLatin1(FieldOrderIniValue(s.field_order)));
	put("deinterlace_notice_shown", yes(s.deinterlace_notice_shown));
```

  - The reader: after `s.game_anticheat = r.flag(QStringLiteral("capture.game_anticheat"), s.game_anticheat);`:

```cpp
	const QString deinterlace_text =
		r.text(QStringLiteral("capture.deinterlace"), QString::fromLatin1(DeinterlaceIniValue(s.deinterlace)));
	if (!ParseDeinterlaceMode(deinterlace_text.toStdString(), &s.deinterlace))
		warnings->append(QStringLiteral("capture.deinterlace=%1: expected off, discard, retro, blend, blend_2x, linear, linear_2x, "
						"yadif or yadif_2x; the default is used")
					 .arg(deinterlace_text));
	const QString field_order_text =
		r.text(QStringLiteral("capture.deinterlace_field_order"), QString::fromLatin1(FieldOrderIniValue(s.field_order)));
	if (!ParseFieldOrder(field_order_text.toStdString(), &s.field_order))
		warnings->append(
			QStringLiteral("capture.deinterlace_field_order=%1: expected top or bottom; the default is used").arg(field_order_text));
	s.deinterlace_notice_shown = r.flag(QStringLiteral("capture.deinterlace_notice_shown"), s.deinterlace_notice_shown);
```

- [ ] **Step 7: Run the unit tests.** `.\build.bat` once (the CMake lists changed), or the configure step and then build only; then `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure`. Expected: PASS, every test including the new ones.

- [ ] **Step 8: Commit.**

```powershell
git add src/core/deinterlace.h src/core/deinterlace.cpp src/core/settings.h src/core/settings.cpp src/CMakeLists.txt tests/test_deinterlace.cpp tests/test_settings.cpp tests/test_profiles.cpp tests/CMakeLists.txt
git commit -m "Plan 26 task 1: the deinterlacing modes, field orders, texts and settings"
```

---

### Task 2: The engine applies it, the interlaced test pattern, and no double counting

**Files:** Create `tests/engine_check_deinterlace.h`, `tests/engine_check_deinterlace.cpp`. Modify `src/engine/engine.h`, `src/engine/engine.cpp`, `src/engine/test_pattern.cpp`, `src/engine/frame_tap.h`, `src/engine/frame_tap.cpp`, `tests/engine_check.cpp`, `tests/CMakeLists.txt` (the engine check's sources).

**Consumes:** Task 1's `DeinterlaceMode`, `FieldOrder`, `IsTwoFieldMode`, `DeinterlaceModeName`, `FieldOrderIniValue`.

**Produces:** `TestPatternMotion::interlaced` (`bool`, default false); `void Engine::setDeinterlace(DeinterlaceMode mode, FieldOrder order)`; `bool Engine::deinterlaceForCheck(DeinterlaceMode *mode, FieldOrder *order) const`; `void FrameTap::setTwoFields(bool on)` (any thread; in this task it only stores the flag); in the engine check `void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap)`.

- [ ] **Step 1: The interlaced test pattern.** `src/engine/engine.h`: add `#include "core/deinterlace.h"`, and to `TestPatternMotion` after `bool clock_from_start = false;`:

```cpp
	// Plan 26: an interlaced picture, two fields woven into each frame: the even lines show the bar where the frame's time puts it,
	// the odd lines half a step further on (the field after it in time, the top field first).
	bool interlaced = false;
```

`src/engine/engine.cpp`, `Engine::setTestPattern`: after `obs_data_set_bool(settings, "clock_from_start", motion.clock_from_start);` add `obs_data_set_bool(settings, "interlaced", motion.interlaced);`.

`src/engine/test_pattern.cpp`: in `struct TestPattern` after `bool clock_from_start = false; ...` add `bool interlaced = false; // plan 26: the odd lines show the bar half a step further on`. In the defaults (beside `obs_data_set_default_int(settings, "step", 8);`) add `obs_data_set_default_bool(settings, "interlaced", false);`. Where the settings are read (after `tp->clock_from_start = obs_data_get_bool(settings, "clock_from_start");`) add `tp->interlaced = obs_data_get_bool(settings, "interlaced");`. In `Run`, replace the bar's line and the white test:

```cpp
		const uint32_t bar = (uint32_t)(((uint64_t)game * tp->step) % tp->width);
		// Plan 26: an interlaced picture shows its second field (the odd lines) half a step later in the bar's motion.
		const uint32_t odd_bar = tp->interlaced ? (uint32_t)((bar + tp->step / 2) % tp->width) : bar;
		for (uint32_t y = 0; y < tp->height; ++y) {
			uint8_t *row = pixels.data() + (size_t)y * tp->width * 4;
			const uint32_t line_bar = (y & 1u) ? odd_bar : bar;
			for (uint32_t x = 0; x < tp->width; ++x) {
				const bool white = y >= tp->height / 2 && x >= line_bar && x < line_bar + 40;
```

(the rest of the loop body stays as it is).

- [ ] **Step 2: The tap's flag and the previous picture.** `src/engine/frame_tap.h`, after `void detach();`:

```cpp
	// Plan 26: a two-field deinterlacing mode is on for the attached source of asynchronous video (Engine::setDeinterlace): the tap
	// also hands on each source frame's second field (see OnMainRendered). Any thread.
	void setTwoFields(bool on);
```

`src/engine/frame_tap.cpp`: in `Impl`, beside `std::atomic<uint64_t> sync_source{0};`, add:

```cpp
	// Plan 26: setTwoFields. Written by the owner thread, read by the graphics thread.
	std::atomic<bool> two_fields{false};
```

and after `FrameTap::detach()`:

```cpp
void FrameTap::setTwoFields(bool on)
{
	d->two_fields.store(on, std::memory_order_release);
}
```

Replace `TapFilterVideo` and the comment above it:

```cpp
// Runs on the graphics thread during the tick, outside the graphics context, under the source's filter mutex, once for each newly
// selected frame. With deinterlacing on (plan 26) libobs also passes the frame it keeps as the previous picture of a pair
// (async_tick in obs-source.c filters prev_async_frame before cur_async_frame) and marks it prev_frame: that frame is never shown on
// its own, so it is no pickup.
obs_source_frame *TapFilterVideo(void *data, obs_source_frame *frame)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (!d || !frame || frame->prev_frame)
		return frame;
	d->pickup(frame->timestamp, d->epoch.load(std::memory_order_acquire));
	return frame;
}
```

- [ ] **Step 3: The engine.** `src/engine/engine.h`, after `void clearCapture();`:

```cpp
	// Plan 26: Video > Deinterlacing. libobs's deinterlacing (obs_source_set_deinterlace_mode and _field_order) on a capture
	// device's source and the test pattern's, now and on every such source made later; window, display and game capture are never
	// given a mode. The frame tap hands on both fields of a two-field mode (core/deinterlace.h, IsTwoFieldMode). Owner thread.
	void setDeinterlace(DeinterlaceMode mode, FieldOrder order);
	// For the checks: the current source's libobs mode and field order; false without a source.
	bool deinterlaceForCheck(DeinterlaceMode *mode, FieldOrder *order) const;
```

`src/engine/engine.cpp`: in the file's anonymous namespace (beside `DshowSettings`):

```cpp
// Plan 26: the program's modes as libobs's, one to one.
obs_deinterlace_mode ObsDeinterlaceMode(DeinterlaceMode mode)
{
	switch (mode) {
	case DeinterlaceMode::Off:
		return OBS_DEINTERLACE_MODE_DISABLE;
	case DeinterlaceMode::Discard:
		return OBS_DEINTERLACE_MODE_DISCARD;
	case DeinterlaceMode::Retro:
		return OBS_DEINTERLACE_MODE_RETRO;
	case DeinterlaceMode::Blend:
		return OBS_DEINTERLACE_MODE_BLEND;
	case DeinterlaceMode::Blend2x:
		return OBS_DEINTERLACE_MODE_BLEND_2X;
	case DeinterlaceMode::Linear:
		return OBS_DEINTERLACE_MODE_LINEAR;
	case DeinterlaceMode::Linear2x:
		return OBS_DEINTERLACE_MODE_LINEAR_2X;
	case DeinterlaceMode::Yadif:
		return OBS_DEINTERLACE_MODE_YADIF;
	case DeinterlaceMode::Yadif2x:
		return OBS_DEINTERLACE_MODE_YADIF_2X;
	}
	return OBS_DEINTERLACE_MODE_DISABLE;
}

DeinterlaceMode ModeFromObs(obs_deinterlace_mode mode)
{
	for (const DeinterlaceMode m : kDeinterlaceModes)
		if (ObsDeinterlaceMode(m) == mode)
			return m;
	return DeinterlaceMode::Off;
}
```

In `Engine::Impl`, beside `int audio_delay_ms = 0;`:

```cpp
	// Plan 26: Engine::setDeinterlace's choice, applied to every capture device and test pattern source.
	DeinterlaceMode deinterlace = DeinterlaceMode::Off;
	FieldOrder field_order = FieldOrder::Top;
```

and after `applyAudio()`:

```cpp
	// Plan 26: the deinterlacing on the current source when it is a capture device's or the test pattern's (kind Card; a source of
	// asynchronous video), and whether the tap hands on second fields. Window, display and game capture get no mode.
	void applyDeinterlace()
	{
		const bool card = source && kind == CaptureKind::Card;
		if (card) {
			obs_source_set_deinterlace_mode(source, ObsDeinterlaceMode(deinterlace));
			obs_source_set_deinterlace_field_order(source, field_order == FieldOrder::Bottom ? OBS_DEINTERLACE_FIELD_ORDER_BOTTOM
												      : OBS_DEINTERLACE_FIELD_ORDER_TOP);
		}
		tap.setTwoFields(card && IsTwoFieldMode(deinterlace));
	}
```

In `clearSource()`, after `tap.detach();` add `tap.setTwoFields(false); // plan 26: a new source decides again (applyDeinterlace)`. In `Engine::setCapture`'s Card branch, replace `if (source) d->setSource(source); // ...` with:

```cpp
		if (source) {
			d->setSource(source); // the card's own source carries its sound
			d->applyDeinterlace(); // plan 26
		}
```

In `Engine::setTestPattern`, after `d->test_pattern = true;` add `d->applyDeinterlace(); // plan 26: kind is Card now`. Then the two methods (beside `Engine::clearCapture`):

```cpp
void Engine::setDeinterlace(DeinterlaceMode mode, FieldOrder order)
{
	d->deinterlace = mode;
	d->field_order = order;
	if (d->running)
		d->applyDeinterlace();
}

bool Engine::deinterlaceForCheck(DeinterlaceMode *mode, FieldOrder *order) const
{
	if (!d->running || !d->source)
		return false;
	*mode = ModeFromObs(obs_source_get_deinterlace_mode(d->source));
	*order = obs_source_get_deinterlace_field_order(d->source) == OBS_DEINTERLACE_FIELD_ORDER_BOTTOM ? FieldOrder::Bottom
													 : FieldOrder::Top;
	return true;
}
```

- [ ] **Step 4: The failing engine check.** Create `tests/engine_check_deinterlace.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26), on the engine's interlaced 640x360 test pattern at 30 fps.
#pragma once

namespace yavcu {
class Engine;
class FrameTap;
} // namespace yavcu

// "deinterlacing, one field (plan 26)": Off and each one-field mode give one picture per source frame, with the previous picture
// libobs pairs a frame with not counted; the choice reaches the source and stays for a new one. Leaves Off and Top.
void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap);
```

Create `tests/engine_check_deinterlace.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26; engine_check_deinterlace.h).
#include "engine_check_deinterlace.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>
#include "core/deinterlace.h"
#include "core/frame_message.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "engine_check_common.h"

using yavcu::DeinterlaceMode;
using yavcu::FieldOrder;

namespace {

// What the tap published while the check consumed it for `ms`: the messages, and the growth of the tap's counters.
struct Run {
	std::vector<yavcu::FrameMessage> messages;
	uint64_t skipped = 0;
	uint64_t cancelled = 0;
	uint64_t gaps = 0;
};

void Drain(yavcu::FrameTap &tap)
{
	yavcu::FrameMessage m;
	while (tap.pop(&m)) {
	}
}

Run Consume(yavcu::FrameTap &tap, DWORD ms)
{
	Run run;
	const yavcu::IFrameSource::SourceLoss before = tap.loss();
	const DWORD start = GetTickCount();
	yavcu::FrameMessage m;
	while (GetTickCount() - start < ms) {
		while (tap.pop(&m))
			run.messages.push_back(m);
		Sleep(2);
	}
	const yavcu::IFrameSource::SourceLoss after = tap.loss();
	run.skipped = after.skipped - before.skipped;
	run.cancelled = after.cancelled - before.cancelled;
	run.gaps = after.upstream_gaps - before.upstream_gaps;
	return run;
}

// The interlaced pattern at 640x360 and 30 fps on a 640x360 canvas, with `mode` and `order`, settled for 300 ms.
void Start(yavcu::Engine &engine, yavcu::FrameTap &tap, DeinterlaceMode mode, FieldOrder order, bool with_audio = false)
{
	engine.setDeinterlace(mode, order);
	yavcu::TestPatternMotion motion;
	motion.interlaced = true;
	engine.setTestPattern(640, 360, 30, with_audio, motion);
	engine.setCanvasSize(640, 360);
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	WaitFor([&] { Drain(tap); return false; }, 300);
}

} // namespace

void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap)
{
	std::printf("deinterlacing, one field (plan 26)\n");
	const DWORD section_start = GetTickCount();
	// The choice reaches the source, and a new source gets it too.
	Start(engine, tap, DeinterlaceMode::Yadif, FieldOrder::Bottom);
	DeinterlaceMode mode = DeinterlaceMode::Off;
	FieldOrder order = FieldOrder::Top;
	const bool read = engine.deinterlaceForCheck(&mode, &order);
	std::printf("the source's mode after Yadif, bottom first: %s, %s\n", yavcu::DeinterlaceModeName(mode),
		    yavcu::FieldOrderIniValue(order));
	Check(read && mode == DeinterlaceMode::Yadif && order == FieldOrder::Bottom,
	      "a new test pattern source gets the deinterlacing chosen before it (Yadif, bottom field first)");
	engine.setDeinterlace(DeinterlaceMode::Discard, FieldOrder::Top);
	Check(engine.deinterlaceForCheck(&mode, &order) && mode == DeinterlaceMode::Discard && order == FieldOrder::Top,
	      "a choice reaches the running source at once (Discard, top field first)");

	// Off and each one-field mode: one picture per source frame (30 fps for 1.5 s: about 45), nothing skipped or cancelled.
	for (const DeinterlaceMode m : {DeinterlaceMode::Off, DeinterlaceMode::Discard, DeinterlaceMode::Blend, DeinterlaceMode::Linear,
					DeinterlaceMode::Yadif}) {
		Start(engine, tap, m, FieldOrder::Top);
		const uint64_t fields_before = tap.secondFieldsForCheck();
		const Run run = Consume(tap, 1500);
		const uint64_t fields = tap.secondFieldsForCheck() - fields_before;
		std::printf("%s: %zu frames in 1.5 s, %llu second fields, %llu skipped, %llu cancelled, %llu upstream gaps\n",
			    yavcu::DeinterlaceModeName(m), run.messages.size(), (unsigned long long)fields, (unsigned long long)run.skipped,
			    (unsigned long long)run.cancelled, (unsigned long long)run.gaps);
		Check(run.messages.size() >= 40 && run.messages.size() <= 50 && fields == 0 && run.skipped == 0 && run.cancelled == 0 &&
			      run.gaps <= 2,
		      (std::string(yavcu::DeinterlaceModeName(m)) +
		       ": one picture per source frame (40 to 50 in 1.5 s at 30 fps), no second field, nothing skipped or cancelled, at "
		       "most 2 upstream gaps")
			      .c_str());
	}
	engine.setDeinterlace(DeinterlaceMode::Off, FieldOrder::Top);
	std::printf("deinterlacing, one field: %lu ms\n", GetTickCount() - section_start);
}
```

`secondFieldsForCheck` comes in Task 3; in this task add it to the tap already, returning 0 (Task 3 counts): in `frame_tap.h` after `uint64_t compareDroppedForCheck() const;`:

```cpp
	// For the checks only (plan 26): the second-field pictures of a two-field deinterlacing mode published so far. Any thread.
	uint64_t secondFieldsForCheck() const;
```

and in `frame_tap.cpp`, in `Impl` beside `std::atomic<uint64_t> unchanged{0};` add `std::atomic<uint64_t> second_fields{0}; // see secondFieldsForCheck`, and after `FrameTap::unchangedForCheck`:

```cpp
uint64_t FrameTap::secondFieldsForCheck() const
{
	return d->second_fields.load(std::memory_order_relaxed);
}
```

`tests/engine_check.cpp`: add `#include "engine_check_deinterlace.h"` after `#include "engine_check_reshade.h"`, and after `CheckReshadeFilter(engine, tap, temp);`:

```cpp
	// Plan 26: deinterlacing on the interlaced test pattern (engine_check_deinterlace.cpp).
	CheckDeinterlaceOneField(engine, tap);
```

`tests/CMakeLists.txt`: the engine check's sources become `engine_check.cpp engine_check_common.h engine_check_reshade.h engine_check_reshade.cpp engine_check_deinterlace.h engine_check_deinterlace.cpp`.

- [ ] **Step 5: Run the engine check.** Configure and build, then `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^engine$' --output-on-failure`. Expected: every new line passes; the only failure is the known sound line. Before Step 2's `prev_frame` change a one-field mode could count libobs's previous pictures; the new lines must pass with it. Check the section's printed duration (under 15 s) and the whole entry's time (under 93 s).

- [ ] **Step 6: Commit.**

```powershell
git add src/engine/engine.h src/engine/engine.cpp src/engine/test_pattern.cpp src/engine/frame_tap.h src/engine/frame_tap.cpp tests/engine_check_deinterlace.h tests/engine_check_deinterlace.cpp tests/engine_check.cpp tests/CMakeLists.txt
git commit -m "Plan 26 task 2: the engine applies the deinterlacing; the interlaced test pattern; the previous picture is no pickup"
```

---

### Task 3: The second field of a two-field mode

**Files:** Modify `src/engine/frame_tap.cpp`, `src/engine/frame_tap.h` (comments), `src/core/frame_message.h` (the serial-gap comment), `tests/engine_check_deinterlace.h`, `tests/engine_check_deinterlace.cpp`, `tests/engine_check.cpp`.

**Consumes:** Task 2's `FrameTap::setTwoFields`, `Impl::two_fields`, `Impl::second_fields`, `TestPatternMotion::interlaced`, `Engine::setDeinterlace`; the comparison of plan 21 (`issueCompare`, `readCompare`, `compare_code`).

**Produces:** second-field pictures published at `t + interval / 2` (decisions 3 and 4); `FrameTap::secondFieldsForCheck()` counting them; in the engine check `void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap)`.

Read first: `obs-studio/libobs/obs-source-deinterlace.c` (`deinterlace_get_closest_frames`, `deinterlace_render`: `frame2` turns on at `deinterlace_frame_ts + deinterlace_offset + deinterlace_half_duration - TWOX_TOLERANCE`), `obs-studio/libobs/data/deinterlace_discard_2x.effect` and `deinterlace_base.effect` (which field Retro shows first for `field_order`), and in `frame_tap.cpp` `OnMainRendered`, `publishReady` and `publish`.

- [ ] **Step 1: The failing engine check.** In `tests/engine_check_deinterlace.h` add:

```cpp
// "deinterlacing, two fields (plan 26)": each two-field mode hands on about two pictures per source frame, the second half a frame
// interval after the first; Retro's bar moves forward at every step with the top field first and steps back with the bottom field
// first; the sync mark still lands on the first frame at or after the beep. Leaves Off and Top.
void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap);
```

In `tests/engine_check_deinterlace.cpp` add `#include <d3d11_1.h>`, `#include <wrl/client.h>`, `#include <array>`, `#include "core/frame_message.h"` (if not there yet), then in the anonymous namespace:

```cpp
// The bar's place in a published frame: the first white pixel (B, G and R above 200) of row 270, in the lower half where the test
// pattern draws its bar. The frame is read from the ring's shared texture on a device of the check's own (the default adapter,
// the engine's), right after its pop, while its slot still holds it.
class BarReader {
public:
	bool open()
	{
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
					     D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context_.GetAddressOf())))
			return false;
		return SUCCEEDED(device.As(&device_));
	}
	// -1 when the frame cannot be read or shows no bar.
	int barOf(yavcu::FrameTap &tap, const yavcu::FrameMessage &m)
	{
		if (!device_)
			return -1;
		if (m.ring_generation != generation_) {
			generation_ = 0;
			textures_ = {};
			staging_.Reset();
			tap.withRing([&](const yavcu::RingInfo &ring) {
				if (ring.generation == m.ring_generation) {
					generation_ = ring.generation;
					handles_ = ring.handles;
					width_ = ring.width;
					height_ = ring.height;
				}
			});
			if (!generation_)
				return -1;
		}
		if (m.slot >= yavcu::kRingSlots || height_ <= 270)
			return -1;
		if (!textures_[m.slot] && FAILED(device_->OpenSharedResource1(handles_[m.slot], IID_PPV_ARGS(textures_[m.slot].GetAddressOf()))))
			return -1;
		if (!staging_) {
			D3D11_TEXTURE2D_DESC desc = {};
			desc.Width = width_;
			desc.Height = 1;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_STAGING;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (FAILED(device_->CreateTexture2D(&desc, nullptr, staging_.GetAddressOf())))
				return -1;
		}
		const D3D11_BOX row = {0, 270, 0, width_, 271, 1};
		context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, textures_[m.slot].Get(), 0, &row);
		D3D11_MAPPED_SUBRESOURCE mapped = {};
		if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return -1;
		const uint8_t *px = static_cast<const uint8_t *>(mapped.pData);
		int bar = -1;
		for (uint32_t x = 0; x < width_ && bar < 0; ++x)
			if (px[x * 4] > 200 && px[x * 4 + 1] > 200 && px[x * 4 + 2] > 200)
				bar = (int)x;
		context_->Unmap(staging_.Get(), 0);
		return bar;
	}

private:
	Microsoft::WRL::ComPtr<ID3D11Device1> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	uint32_t generation_ = 0;
	std::array<void *, yavcu::kRingSlots> handles_{};
	uint32_t width_ = 0;
	uint32_t height_ = 0;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, yavcu::kRingSlots> textures_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_;
};

// The bar's places of the frames published while consuming for `ms`, in order (-1 for one not read).
std::vector<int> ConsumeBars(yavcu::FrameTap &tap, BarReader &reader, DWORD ms, std::vector<yavcu::FrameMessage> *messages)
{
	std::vector<int> bars;
	const DWORD start = GetTickCount();
	yavcu::FrameMessage m;
	while (GetTickCount() - start < ms) {
		while (tap.pop(&m)) {
			bars.push_back(reader.barOf(tap, m));
			if (messages)
				messages->push_back(m);
		}
		Sleep(1);
	}
	return bars;
}

// Of the steps between consecutive bars that were read: how many move forward (0 < step < 320 on the 640 wide picture) and how
// many move back.
void CountSteps(const std::vector<int> &bars, int *forward, int *back)
{
	*forward = 0;
	*back = 0;
	for (size_t i = 1; i < bars.size(); ++i) {
		if (bars[i] < 0 || bars[i - 1] < 0)
			continue;
		const int step = (bars[i] - bars[i - 1] + 640) % 640;
		if (step > 0 && step < 320)
			++*forward;
		else if (step >= 320)
			++*back;
	}
}
```

and the section (after `CheckDeinterlaceOneField`):

```cpp
void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap)
{
	std::printf("deinterlacing, two fields (plan 26)\n");
	const DWORD section_start = GetTickCount();
	// Each two-field mode: about two pictures per source frame (30 fps for 1.5 s: 45 frames, about 90 pictures), the second field
	// half a frame interval after its frame (33.3 ms / 2, within 2 ms), nothing skipped or cancelled.
	for (const DeinterlaceMode m : {DeinterlaceMode::Retro, DeinterlaceMode::Blend2x, DeinterlaceMode::Linear2x,
					DeinterlaceMode::Yadif2x}) {
		Start(engine, tap, m, FieldOrder::Top);
		const uint64_t fields_before = tap.secondFieldsForCheck();
		const Run run = Consume(tap, 1500);
		const uint64_t fields = tap.secondFieldsForCheck() - fields_before;
		size_t half_steps = 0, steps = 0;
		for (size_t i = 1; i < run.messages.size(); ++i) {
			const uint64_t a = run.messages[i - 1].capture_ts_ns, b = run.messages[i].capture_ts_ns;
			if (b <= a)
				continue;
			++steps;
			const uint64_t step = b - a;
			if (step >= 14'666'667ull && step <= 18'666'667ull)
				++half_steps;
		}
		std::printf("%s: %zu pictures in 1.5 s, %llu second fields, %zu of %zu steps half a frame interval, %llu skipped, %llu "
			    "cancelled\n",
			    yavcu::DeinterlaceModeName(m), run.messages.size(), (unsigned long long)fields, half_steps, steps,
			    (unsigned long long)run.skipped, (unsigned long long)run.cancelled);
		Check(run.messages.size() >= 81 && run.messages.size() <= 95 && fields >= 36 && steps > 0 && half_steps * 10 >= steps * 9 &&
			      run.skipped == 0 && run.cancelled == 0,
		      (std::string(yavcu::DeinterlaceModeName(m)) +
		       ": about two pictures per source frame (81 to 95 in 1.5 s at 30 fps, at least 36 second fields), at least 90 % of the "
		       "steps half a frame interval apart (16.7 ms within 2 ms), nothing skipped or cancelled")
			      .c_str());
	}

	// Retro's field order: the bar moves forward at every step with the top field first, and steps back with the bottom one.
	BarReader reader;
	const bool reader_open = reader.open();
	Check(reader_open, "the check's own device opens (for reading the bar from the published frames)");
	if (reader_open) {
		Start(engine, tap, DeinterlaceMode::Retro, FieldOrder::Top);
		const std::vector<int> top = ConsumeBars(tap, reader, 1500, nullptr);
		int forward = 0, back = 0;
		CountSteps(top, &forward, &back);
		std::printf("Retro, top field first: %zu pictures, %d steps forward, %d back\n", top.size(), forward, back);
		Check(forward >= 60 && back <= forward / 20,
		      "Retro with the top field first: the bar moves forward at nearly every step (at least 60 forward, back at most 5 %)");
		Start(engine, tap, DeinterlaceMode::Retro, FieldOrder::Bottom);
		const std::vector<int> bottom = ConsumeBars(tap, reader, 1500, nullptr);
		CountSteps(bottom, &forward, &back);
		std::printf("Retro, bottom field first: %zu pictures, %d steps forward, %d back\n", bottom.size(), forward, back);
		Check(back >= 20, "Retro with the bottom field first: the bar steps back between the fields (at least 20 steps back)");
	}

	// The sync mark with Retro (the pattern with sound): the first frame at or after the beep is the gray one, once.
	Start(engine, tap, DeinterlaceMode::Retro, FieldOrder::Top, true);
	const bool armed = tap.armSyncMark();
	int marked = 0;
	auto drain_marks = [&] {
		yavcu::FrameMessage m;
		while (tap.pop(&m))
			if (m.sync_mark)
				++marked;
	};
	const bool done = WaitFor([&] {
		drain_marks();
		const yavcu::FrameTap::SyncMark mark = tap.syncMark();
		return mark.frame_ns && mark.beep_done && marked > 0;
	}, 3000);
	WaitFor([&] { drain_marks(); return false; }, 500);
	const yavcu::FrameTap::SyncMark mark = tap.syncMark();
	std::printf("Retro sync mark: frame - beep %.1f ms, marked messages %d\n",
		    mark.frame_ns >= mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0, marked);
	Check(armed && done && mark.beep_ns && mark.frame_ns >= mark.beep_ns && mark.frame_ns - mark.beep_ns <= 34'000'000 && marked == 1,
	      "with Retro the sync mark lands on the first source frame at or after the beep, once");
	tap.cancelSyncMark();

	engine.setDeinterlace(DeinterlaceMode::Off, FieldOrder::Top);
	std::printf("deinterlacing, two fields: %lu ms\n", GetTickCount() - section_start);
}
```

`tests/engine_check.cpp`: after `CheckDeinterlaceOneField(engine, tap);` add `CheckDeinterlaceTwoFields(engine, tap);`.

- [ ] **Step 2: Run it to see it fail.** Build and run the `engine` entry. Expected: the two-field lines fail (about 45 pictures in 1.5 s, 0 second fields); the bar lines may fail too.

- [ ] **Step 3: The tap's field state.** `src/engine/frame_tap.cpp`, in `Impl` after `bool pending_lost = false;`:

```cpp
	// Plan 26, two-field modes (decisions 3 and 4 of the plan). previous_picture_ts: the time of the frame libobs passed as the
	// previous picture of a pair in this tick (TapFilterVideo), 0 when none; source_frame_ts: the last source frame picked up;
	// field_ts: when the last source frame's second field is shown, 0 when none is due; field_epoch: the epoch it belongs to;
	// field_pickup: the pickup not yet handled is a second field's.
	uint64_t previous_picture_ts = 0;
	uint64_t source_frame_ts = 0;
	uint64_t field_ts = 0;
	uint32_t field_epoch = 0;
	bool field_pickup = false;
```

In `struct Pending` after `bool compare = false;` add `bool field = false; // plan 26: a second field (published at its own time)`.

In `TapFilterVideo`, record the previous picture's time instead of only returning:

```cpp
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (!d || !frame)
		return frame;
	if (frame->prev_frame) {
		d->previous_picture_ts = frame->timestamp; // the second field's interval counts from it (pickup)
		return frame;
	}
	d->pickup(frame->timestamp, d->epoch.load(std::memory_order_acquire));
	return frame;
```

(and add to its comment: `its time is kept for the second field's interval (see pickup).`)

At the end of `pickup()` (after the sync test's block):

```cpp
		// Plan 26: a two-field mode shows this frame's second field half a frame interval after it, as libobs's
		// deinterlace_half_duration: half the time since the frame before it (the previous picture of the pair, else the last
		// source frame), or the learned interval when that time is not usable. A source that draws itself never has two fields.
		field_ts = 0;
		if (two_fields.load(std::memory_order_acquire)) {
			constexpr uint64_t kMaxFieldIntervalNs = 100'000'000ull;
			const uint64_t before = previous_picture_ts ? previous_picture_ts : source_frame_ts;
			uint64_t interval = before && timestamp > before ? timestamp - before : 0;
			if (!interval || interval >= kMaxFieldIntervalNs)
				interval = gaps.interval();
			if (interval && interval < kMaxFieldIntervalNs) {
				field_ts = timestamp + interval / 2;
				field_epoch = current_epoch;
			}
		}
		previous_picture_ts = 0;
		source_frame_ts = timestamp;
```

After `pickup()` add the field pickup:

```cpp
	// Plan 26: a pickup of the canvas for the last source frame's second field (two-field modes), made by OnMainRendered: compared
	// with the last frame handed on and published only when the canvas changed, at the field's own time. Not counted by the gap
	// estimate, and never the sync test's gray frame.
	void fieldPickup(uint32_t current_epoch)
	{
		capture_ts = field_ts;
		pickup_ns = NowNs();
		pickup_epoch = current_epoch;
		++seen_serial;
		field_pickup = true;
	}
```

- [ ] **Step 4: The comparison's shader for two fields.** Move the compile of `FrameTap::attachTo` into an `Impl` member used by both, unchanged in effect:

```cpp
	// The comparison's shader (Task 2b of plan 21), compiled once by the owner thread before the store that lets the graphics
	// thread use it (sync_source, or two_fields for plan 26).
	void compileCompare()
	{
		if (compare_compile_tried)
			return;
		compare_compile_tried = true;
		ComPtr<ID3DBlob> errors;
		const HRESULT hr = D3DCompile(kCompareShader, sizeof(kCompareShader) - 1, "yavcu_frame_compare", nullptr, nullptr, "cs_changed",
					      "cs_5_0", 0, 0, &compare_code, &errors);
		if (FAILED(hr)) {
			compare_code.Reset();
			blog(LOG_ERROR,
			     "YAVCU frame tap: could not compile the comparison of window and display capture frames (0x%08lX)%s%s; every "
			     "frame of the canvas is handed on",
			     (unsigned long)hr, errors ? ": " : "", errors ? static_cast<const char *>(errors->GetBufferPointer()) : "");
		}
	}
```

`attachTo` calls `d->compileCompare();` where the block was. `setTwoFields` becomes:

```cpp
void FrameTap::setTwoFields(bool on)
{
	if (on)
		d->compileCompare(); // before the store: the graphics thread reads compare_code only after seeing it
	d->two_fields.store(on, std::memory_order_release);
}
```

(`setTwoFields` is called by the engine on the owner thread only, as `attachTo` is; correct its header comment from "Any thread." to "Owner thread.")

- [ ] **Step 5: `OnMainRendered`.** After the block `if (sync) { ... }` that makes a source-that-draws-itself pickup, add:

```cpp
	// Plan 26: a two-field mode's second field. Once every pickup of the source is handled, each frame of the canvas after a source
	// frame is a pickup compared with the last frame handed on; the change is the second field. Only with room in the queue and the
	// pending list, so it never displaces a frame or counts a skip.
	if (!sync && d->seen_serial == d->sent_serial && d->field_ts && d->field_epoch == epoch &&
	    d->two_fields.load(std::memory_order_acquire) && d->compare_code &&
	    d->queue.size() + d->pending_count < FrameQueue::kCapacity && d->pending_count < kMaxPending)
		d->fieldPickup(epoch);
```

Where the compared flag is decided (the block `bool compare = false; if (sync) { ... }`), extend it:

```cpp
	bool compare = false;
	if (sync) {
		// (the existing block, unchanged)
	} else if (d->field_pickup) {
		// A second field (plan 26) is always compared, with the newest frame handed on or on its way. When it cannot be (a lost
		// pending frame, no comparison), it is not handed on, and no more second fields are taken for this source frame.
		const uint32_t reference = d->pending_count ? d->pendingAt(d->pending_count - 1).slot : d->protected_slot;
		compare = !d->pending_lost && reference != kNoSlot && d->issueCompare(slot, reference);
		if (!compare) {
			d->field_pickup = false;
			d->field_ts = 0;
			++d->unchanged;
			++d->totals.unchanged;
			return;
		}
	} else {
		d->pending_lost = false; // a source frame goes out uncompared: later second fields compare with it
	}
```

(The `return` leaves the slot free: it is not marked pending, and no query was ended for it.) Where the pending entry is filled, after `entry.compare = compare;`:

```cpp
	entry.field = d->field_pickup;
	d->field_pickup = false;
```

In `publish()`, after `++handoffs;`:

```cpp
		if (entry.field) {
			++second_fields;
			if (entry.capture_ts == field_ts)
				field_ts = 0; // this frame's second field is out: no more pickups for it
		}
```

- [ ] **Step 6: The comments.** `frame_tap.h`, `attachTo`'s comment: add `A two-field deinterlacing mode (plan 26, setTwoFields) also takes the canvas at the frames of the canvas after each source frame, compared as above, and hands on the change, the second field, at its own time.` After `unchangedForCheck`'s comment, add that a second field's pickup whose canvas had not changed counts there too. `src/core/frame_message.h`, the serial-gap paragraph: after `or, for a source that draws itself (window and display capture), a frame of the canvas that had not changed since the last message, which is not a loss (FrameTap::unchangedForCheck)` add `; with a two-field deinterlacing mode (plan 26), likewise a pickup for a second field whose canvas had not changed`.

- [ ] **Step 7: Run the engine check.** Build and run the `engine` entry. Expected: every deinterlacing line passes; the only failure is the known sound line; the earlier lines (including Task 2's one-field section, the preview, the queue-full path, the sync mark and the window capture lines) are unchanged. If Retro's top-first line fails and its bottom-first line shows the bar always moving forward, read `deinterlace_discard_2x.effect` and `deinterlace_base.effect` for which field Retro shows first, and report it to the controller rather than changing the test pattern. Check the sections' printed durations (together under 30 s) and the entry's time (under 93 s).

- [ ] **Step 8: Run `selftest` and `ui`** to see that the tap still behaves for the test pattern and window capture with deinterlacing Off: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^(selftest|ui)$' --output-on-failure`. Expected: as before this task (only the known flaky lines may fail).

- [ ] **Step 9: Commit.**

```powershell
git add src/engine/frame_tap.cpp src/engine/frame_tap.h src/core/frame_message.h tests/engine_check_deinterlace.h tests/engine_check_deinterlace.cpp tests/engine_check.cpp
git commit -m "Plan 26 task 3: the frame tap hands on the second field of a two-field mode at its own time"
```

---

### Task 4: Video > Deinterlacing

**Files:** Create `src/ui/main_window_deinterlace.cpp`, `src/app/ui_check_deinterlace.cpp`. Modify `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_notices.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_video.cpp`, `src/CMakeLists.txt` (the `yavcu` sources).

**Consumes:** Task 1's texts and settings; Task 2's `Engine::setDeinterlace`, `Engine::deinterlaceForCheck`, `TestPatternMotion::interlaced`; Task 3's two-field behaviour.

**Produces:** the submenu (spec, "What the owner gets"); `MainWindow::setInterlacedPatternForCheck(bool)`, `MainWindow::setDeinterlaceNoticeShownForCheck(bool)`; `uicheck::CheckDeinterlace(yavcu::Engine &engine, MainWindow &window)`.

- [ ] **Step 1: The failing ui check.** `src/app/ui_check_video.cpp`, `CheckVideoMenu`: the expected list becomes `Frame Generation, Frame Rate Limit, Keep Aspect Ratio, VSync, Renderer, Preferred GPU, Deinterlacing, Crop..., Scaling, Filters..., Filters Enabled` (add `QStringLiteral("Deinterlacing"),` after `QStringLiteral("Preferred GPU"),`) and its check text says `..., Preferred GPU, Deinterlacing, Crop..., ...`.

`src/app/ui_check_sections.h`, after `CheckVideoMenu`'s declaration:

```cpp
// Video > Deinterlacing (plan 26) on the 30 fps test pattern: its place after Preferred GPU and before Crop..., its title, status
// tip, entries, object names, exclusive groups, ticks, access keys and status tips; a choice ticked, its message, the engine's
// source following it, the notice recorded once; the field order; about 60 pictures a second with Retro on the interlaced pattern;
// greyed with display capture and back with the test pattern, the choice kept. Leaves Off, the top field first and the plain
// pattern.
void CheckDeinterlace(yavcu::Engine &engine, MainWindow &window);
```

Create `src/app/ui_check_deinterlace.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's Video > Deinterlacing section (plan 26).
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QListWidget>
#include <QMenu>
#include <QRadioButton>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/deinterlace.h"
#include "core/frame_stats.h"
#include "engine/engine.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

void CheckDeinterlace(Engine &engine, MainWindow &window)
{
	Line(QStringLiteral("deinterlacing (plan 26)"));
	QElapsedTimer section;
	section.start();
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *menu = window.findChild<QMenu *>(QStringLiteral("deinterlaceMenu"));
	QMenu *gpu = window.findChild<QMenu *>(QStringLiteral("preferredGpu"));
	QAction *crop = window.findChild<QAction *>(QStringLiteral("crop"));
	const QList<QAction *> video_actions = video ? video->actions() : QList<QAction *>();
	const qsizetype at = menu ? video_actions.indexOf(menu->menuAction()) : -1;
	Check(video && menu && gpu && crop && at > 0 && at + 1 < video_actions.size() &&
		      video_actions[at - 1] == gpu->menuAction() && video_actions[at + 1] == crop,
	      "Video > Deinterlacing (deinterlaceMenu) comes after Preferred GPU and before Crop...");
	if (!menu)
		return;
	Check(menu->menuAction()->text() == QStringLiteral("&Deinterlacing") &&
		      menu->statusTip() == QString::fromLatin1(DeinterlaceMenuStatusTip()),
	      "the submenu's title is \"&Deinterlacing\" and its status tip is the spec's");

	// The entries: the nine modes, a separator, the two field orders.
	QStringList expected;
	for (const DeinterlaceMode mode : kDeinterlaceModes)
		expected << QString::fromLatin1(DeinterlaceMenuText(mode));
	for (const FieldOrder order : kFieldOrders)
		expected << QString::fromLatin1(FieldOrderMenuText(order));
	const QStringList texts = EntryTexts(*menu);
	Line(QStringLiteral("Deinterlacing entries: %1").arg(texts.join(QStringLiteral(" | "))));
	const QList<QAction *> actions = menu->actions();
	Check(texts == expected && actions.size() == 12 && actions[9]->isSeparator(),
	      "the submenu holds Off, Discard, Retro, Blend, Blend 2x, Linear, Linear 2x, Yadif, Yadif 2x, a separator, Top Field First "
	      "and Bottom Field First");
	QStringList keys;
	Check(UniqueKeys(texts, &keys), "every Deinterlacing entry has an access key and no two share one");
	Line(QStringLiteral("Deinterlacing access keys: %1").arg(keys.join(QStringLiteral(", "))));
	bool named = true, groups = true, tips = true;
	QActionGroup *mode_group = nullptr;
	QActionGroup *order_group = nullptr;
	for (const DeinterlaceMode mode : kDeinterlaceModes) {
		QAction *a = window.findChild<QAction *>(QString::fromLatin1(DeinterlaceObjectName(mode)));
		named = named && a && a->isCheckable();
		if (!a)
			continue;
		mode_group = mode_group ? mode_group : a->actionGroup();
		groups = groups && a->actionGroup() && a->actionGroup() == mode_group && mode_group->isExclusive();
		tips = tips && a->statusTip() == QString::fromLatin1(DeinterlaceStatusTip(mode));
	}
	for (const FieldOrder order : kFieldOrders) {
		QAction *a = window.findChild<QAction *>(QString::fromLatin1(FieldOrderObjectName(order)));
		named = named && a && a->isCheckable();
		if (!a)
			continue;
		order_group = order_group ? order_group : a->actionGroup();
		groups = groups && a->actionGroup() && a->actionGroup() == order_group && order_group->isExclusive();
		tips = tips && a->statusTip() == QString::fromLatin1(FieldOrderStatusTip(order));
	}
	Check(named && groups && mode_group != order_group, "every entry is named and checkable; the modes and the orders are two exclusive groups");
	Check(tips, "every entry has the spec's status tip");
	if (!named)
		return;
	auto entry = [&](const char *object) { return window.findChild<QAction *>(QString::fromLatin1(object)); };
	Check(entry("deinterlaceOff")->isChecked() && entry("fieldOrderTop")->isChecked() && menu->menuAction()->isEnabled(),
	      "at the start Off and Top Field First are ticked, and the submenu is enabled with the test pattern");

	// Retro: ticked, its message, the source follows, the notice once.
	window.setDeinterlaceNoticeShownForCheck(false);
	const QString notice = QString::fromLatin1(DeinterlaceNoticeText());
	const qsizetype notices_before = window.noticesForCheck().count(notice);
	window.clearMessagesForCheck();
	entry("deinterlaceRetro")->trigger();
	RunFor(200);
	DeinterlaceMode mode = DeinterlaceMode::Off;
	FieldOrder order = FieldOrder::Top;
	const bool read = engine.deinterlaceForCheck(&mode, &order);
	Line(QStringLiteral("Retro chosen: messages \"%1\", the source's mode %2")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")), QString::fromLatin1(DeinterlaceModeName(mode))));
	Check(entry("deinterlaceRetro")->isChecked() && !entry("deinterlaceOff")->isChecked() &&
		      window.settings().deinterlace == DeinterlaceMode::Retro &&
		      window.messagesForCheck().contains(QStringLiteral("Deinterlacing: Retro")) && read && mode == DeinterlaceMode::Retro,
	      "Retro is ticked, set, says \"Deinterlacing: Retro\" and reaches the engine's source");
	Check(window.noticesForCheck().count(notice) == notices_before + 1 && window.settings().deinterlace_notice_shown,
	      "the first mode other than Off records the deinterlacing notice once and sets its flag");
	entry("deinterlaceYadif")->trigger();
	RunFor(200);
	Check(window.noticesForCheck().count(notice) == notices_before + 1 && window.settings().deinterlace == DeinterlaceMode::Yadif,
	      "a second mode records no second notice");

	// The field order.
	window.clearMessagesForCheck();
	entry("fieldOrderBottom")->trigger();
	RunFor(200);
	Check(entry("fieldOrderBottom")->isChecked() && window.settings().field_order == FieldOrder::Bottom &&
		      window.messagesForCheck().contains(QStringLiteral("Field order: bottom first")) &&
		      engine.deinterlaceForCheck(&mode, &order) && order == FieldOrder::Bottom,
	      "Bottom Field First is ticked, set, says \"Field order: bottom first\" and reaches the source");
	entry("fieldOrderTop")->trigger();
	RunFor(100);

	// Retro on the interlaced pattern: about 60 pictures a second from 30 frames.
	window.setInterlacedPatternForCheck(true);
	entry("deinterlaceRetro")->trigger();
	window.restartCaptureForCheck();
	RunFor(1000);
	const StatsSnapshot before = window.stats();
	RunFor(2000);
	const StatsSnapshot after = window.stats();
	const double per_second = (double)(after.presented - before.presented) / 2.0;
	Line(QStringLiteral("Retro on the interlaced 30 fps pattern: %1 pictures presented a second").arg(per_second, 0, 'f', 1));
	Check(per_second >= 54.0, "with Retro on the interlaced 30 fps pattern the window presents at least 54 pictures a second");

	// Greyed with display capture, back with the test pattern, the choice kept.
	if (engine.windowCaptureAvailable()) {
		CaptureSourceDialog *dialog = window.captureSourceDialogForCheck();
		dialog->show();
		RunFor(100);
		auto *display_choice = dialog->findChild<QRadioButton *>(QStringLiteral("displayChoice"));
		auto *display_list = dialog->findChild<QListWidget *>(QStringLiteral("displayList"));
		if (display_choice && display_list) {
			display_choice->setChecked(true);
			if (display_list->currentRow() < 0 && display_list->count() > 0)
				display_list->setCurrentRow(0);
			dialog->accept();
			RunFor(800);
			const bool greyed = !menu->menuAction()->isEnabled();
			const bool display_mode = engine.deinterlaceForCheck(&mode, &order);
			Line(QStringLiteral("display capture: the submenu %1, the source's mode %2")
				     .arg(greyed ? QStringLiteral("greyed") : QStringLiteral("enabled"),
					  QString::fromLatin1(DeinterlaceModeName(mode))));
			Check(greyed && display_mode && mode == DeinterlaceMode::Off && window.settings().deinterlace == DeinterlaceMode::Retro,
			      "with display capture the submenu is greyed, the display source gets no mode, and the setting stays Retro");
		} else {
			Check(false, "the Capture Source dialog has the display choice and list");
		}
		window.useTestPatternForCheck();
		RunFor(800);
		Check(menu->menuAction()->isEnabled() && engine.deinterlaceForCheck(&mode, &order) && mode == DeinterlaceMode::Retro,
		      "back on the test pattern the submenu is enabled again and the new source gets Retro");
		delete window.captureSourceDialogForCheck(); // makes a new dialog and deletes the one before; this one goes too
	} else {
		Line(QStringLiteral("display capture is not available: the greyed submenu is not checked"));
	}

	// Back to Off, the top field first and the plain pattern.
	window.setInterlacedPatternForCheck(false);
	entry("deinterlaceOff")->trigger();
	window.restartCaptureForCheck();
	RunFor(500);
	Line(QStringLiteral("deinterlacing section: %1 ms").arg(section.elapsed()));
}

} // namespace uicheck
```

`UniqueKeys` and `EntryTexts` are `ui_check_video.cpp`'s, declared in `ui_check_sections.h`. In `src/app/ui_check.cpp`, after `uicheck::CheckVideoMenu(window);` add `uicheck::CheckDeinterlace(engine, window);`. Add `app/ui_check_deinterlace.cpp` to the `yavcu` sources in `src/CMakeLists.txt`, after `app/ui_check_reshade.cpp app/ui_check_profiles.cpp`.

- [ ] **Step 2: Run it to see it fail.** Build (configure first: CMake list changed). Expected: the build fails on `setDeinterlaceNoticeShownForCheck` and `setInterlacedPatternForCheck`.

- [ ] **Step 3: MainWindow.** `src/ui/main_window.h`: add `#include "core/deinterlace.h"` with the core includes. Beside `setWindowSoundNoticeShownForCheck`:

```cpp
	void setDeinterlaceNoticeShownForCheck(bool shown) { settings_.deinterlace_notice_shown = shown; }
	// Plan 26: the check window's test pattern weaves two fields (TestPatternMotion::interlaced) from its next start.
	void setInterlacedPatternForCheck(bool on) { interlaced_pattern_for_check_ = on; }
```

Private, beside the window sound notice's declarations:

```cpp
	// Video > Deinterlacing (plan 26, main_window_deinterlace.cpp): the submenu, a mode or field order chosen, the submenu
	// enabled only for a capture device or the test pattern, and the one-time notice (posted and waiting like the window sound
	// notice, recorded in a check's window).
	void addDeinterlaceMenu(QMenu *video);
	void applyDeinterlace(yavcu::DeinterlaceMode mode);
	void applyFieldOrder(yavcu::FieldOrder order);
	void updateDeinterlaceMenu();
	void showDeinterlaceNoticeOnce();
```

Members, beside `bool window_sound_notice_pending_ = false;`:

```cpp
	bool deinterlace_notice_pending_ = false; // the deinterlacing notice waits likewise (plan 26)
	QMenu *deinterlace_menu_ = nullptr;       // Video > Deinterlacing
	bool interlaced_pattern_for_check_ = false;
```

Create `src/ui/main_window_deinterlace.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Deinterlacing (plan 26): MainWindow's part. libobs deinterlaces the capture device's source (Engine::setDeinterlace); the
// preview shows the same picture, so only the main window has the submenu.
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include "core/deinterlace.h"
#include "ui/main_window.h"

using namespace yavcu;

void MainWindow::addDeinterlaceMenu(QMenu *video)
{
	deinterlace_menu_ = video->addMenu(QString::fromLatin1(DeinterlaceMenuTitle()));
	deinterlace_menu_->setObjectName(QStringLiteral("deinterlaceMenu"));
	deinterlace_menu_->setStatusTip(QString::fromLatin1(DeinterlaceMenuStatusTip()));
	QActionGroup *modes = new QActionGroup(deinterlace_menu_);
	modes->setExclusive(true);
	for (const DeinterlaceMode mode : kDeinterlaceModes) {
		QAction *choice = deinterlace_menu_->addAction(QString::fromLatin1(DeinterlaceMenuText(mode)));
		choice->setObjectName(QString::fromLatin1(DeinterlaceObjectName(mode)));
		choice->setStatusTip(QString::fromLatin1(DeinterlaceStatusTip(mode)));
		choice->setCheckable(true);
		choice->setChecked(settings_.deinterlace == mode);
		modes->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, mode] { applyDeinterlace(mode); });
	}
	deinterlace_menu_->addSeparator();
	QActionGroup *orders = new QActionGroup(deinterlace_menu_);
	orders->setExclusive(true);
	for (const FieldOrder order : kFieldOrders) {
		QAction *choice = deinterlace_menu_->addAction(QString::fromLatin1(FieldOrderMenuText(order)));
		choice->setObjectName(QString::fromLatin1(FieldOrderObjectName(order)));
		choice->setStatusTip(QString::fromLatin1(FieldOrderStatusTip(order)));
		choice->setCheckable(true);
		choice->setChecked(settings_.field_order == order);
		orders->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, order] { applyFieldOrder(order); });
	}
	updateDeinterlaceMenu();
}

void MainWindow::applyDeinterlace(DeinterlaceMode mode)
{
	if (mode == settings_.deinterlace)
		return; // the ticked entry chosen again
	settings_.deinterlace = mode;
	engine_.setDeinterlace(settings_.deinterlace, settings_.field_order);
	feedback(QString::fromStdString(DeinterlaceMessage(mode)));
	scheduleSave();
	if (mode != DeinterlaceMode::Off)
		showDeinterlaceNoticeOnce();
}

void MainWindow::applyFieldOrder(FieldOrder order)
{
	if (order == settings_.field_order)
		return;
	settings_.field_order = order;
	engine_.setDeinterlace(settings_.deinterlace, settings_.field_order);
	feedback(QString::fromStdString(FieldOrderMessage(order)));
	scheduleSave();
}

void MainWindow::updateDeinterlaceMenu()
{
	// A capture device or the test pattern only: window, display and game capture are never deinterlaced (the setting is kept).
	if (deinterlace_menu_)
		deinterlace_menu_->setEnabled(pattern_source_ || settings_.capture_kind == CaptureKind::Card);
}

void MainWindow::showDeinterlaceNoticeOnce()
{
	if (settings_.deinterlace_notice_shown || deinterlace_notice_pending_)
		return;
	if (checks_only_) {
		settings_.deinterlace_notice_shown = true;
		scheduleSave();
		notices_for_check_ << QString::fromLatin1(DeinterlaceNoticeText());
		return;
	}
	// Posted like the other notices: the choice's slot must not start the box's event loop.
	deinterlace_notice_pending_ = true;
	queueOlderNotices();
}
```

`src/ui/main_window_menus.cpp`: before `QAction *crop_action = video->addAction(tr("&Crop..."));` add `addDeinterlaceMenu(video); // plan 26: after Preferred GPU, before Crop...`.

`src/ui/main_window.cpp`:
  - In the constructor, after `engine_.setAudioDelayMs(settings_.audio_sync_offset_ms);`: `engine_.setDeinterlace(settings_.deinterlace, settings_.field_order); // plan 26: before the first capture`.
  - `startCapture()`: at its end (after `updateCaptureField(false);`) add `updateDeinterlaceMenu(); // plan 26: the capture kind may have changed`.
  - `createCapture()`: replace `engine_.setTestPattern(640, 360, 30);` with:

```cpp
	if (pattern_source_) {
		TestPatternMotion motion;
		motion.interlaced = interlaced_pattern_for_check_; // plan 26
		engine_.setTestPattern(640, 360, 30, false, motion);
	} else {
		engine_.setCapture(ToConfig(settings_));
	}
```

`src/ui/main_window_notices.cpp`: in `queueOlderNotices`'s condition add `!deinterlace_notice_pending_ &&` after `!window_sound_notice_pending_ &&`. In `showOlderNotice`, after the `window_sound_notice_pending_` branch:

```cpp
	} else if (deinterlace_notice_pending_) {
		deinterlace_notice_pending_ = false;
		settings_.deinterlace_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), QString::fromLatin1(DeinterlaceNoticeTitle()),
					 QString::fromLatin1(DeinterlaceNoticeText()));
```

Add `ui/main_window_deinterlace.cpp` to the `yavcu` sources in `src/CMakeLists.txt` after `ui/main_window_profiles.cpp`.

- [ ] **Step 4: Run the ui check.** Configure, build, `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^ui$' --output-on-failure`. Expected: every new line passes, the Video menu line passes with Deinterlacing, and nothing else changes (only the known flaky lines may fail). The section's printed duration is under 15 s.

- [ ] **Step 5: The full build.** `.\build.bat`. Expected: 8 of 9 entries pass; `engine` fails only on its known sound line. Report the numbers of the new lines.

- [ ] **Step 6: Commit.**

```powershell
git add src/ui/main_window_deinterlace.cpp src/ui/main_window.h src/ui/main_window.cpp src/ui/main_window_menus.cpp src/ui/main_window_notices.cpp src/app/ui_check_deinterlace.cpp src/app/ui_check_sections.h src/app/ui_check.cpp src/app/ui_check_video.cpp src/CMakeLists.txt
git commit -m "Plan 26 task 4: Video > Deinterlacing"
```

---

### Task 5: HANDOFF

**Files:** Modify `HANDOFF.md`.

- [ ] **Step 1:** Near the top, after the paragraph about the program's icon, a paragraph "Plan 26 (deinterlacing)": the branch, the spec and plan paths, what was built (the submenu, the three keys, `Engine::setDeinterlace`, the tap's previous-picture rule and second fields with their time, the interlaced test pattern, the check sections and their figures from the final `.\build.bat`), the commits, and what was not seen live.
- [ ] **Step 2:** In "For the owner to check", a new numbered step: with the NES or SNES on the capture device, Video > Deinterlacing > Off, then Retro, then Yadif 2x; if motion judders, Bottom Field First; say which looks right, and whether the one-time box appeared once.
- [ ] **Step 3:** In "Next plans, in order", plan 26 as built (not merged), and in "Known limits" the spec's three limits.
- [ ] **Step 4: Commit.**

```powershell
git add HANDOFF.md
git commit -m "Plan 26 task 5: HANDOFF"
```
