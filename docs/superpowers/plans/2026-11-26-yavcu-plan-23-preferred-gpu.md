# Preferred GPU Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Preferred GPU, Lossless Scaling's last option the owner chose: one choice moves the whole program (capture, OBS's canvas, scaling, frame generation, presenting) to the chosen graphics adapter at the next start, with an offer to restart now; a missing or failing adapter falls back to the first one with a pop-up once per start; the checks run on both of the owner's adapters.

**Architecture:** A pure `core/gpu_choice.{h,cpp}` writes the adapters' names (`#2` for a second of the same name), finds the saved one and holds every text. `engine/adapters.{h,cpp}` lists the DXGI adapters (software ones left out), decides the adapter from the saved name (`ChooseGpu`) and starts the engine on it, starting again on the first adapter in the same run when libobs cannot start its graphics there (`StartEngineOnGpu`). `Engine` takes the DXGI index before `start` (`ovi.adapter`, also for every canvas change) and reports the adapter libobs's device is on. `RunViewer` decides once, before the engine starts and before any window is shown; both windows build their `D3D11Presenter` with `engine_.adapterIndex()`, and the presenter gives it to the three output devices, which call `EnumAdapters1(index, ...)` instead of 0. The frame tap (libobs's device), the scaling chain, the generator and AMF FRC use the devices they are given, so they follow. The main window's Video menu gains the submenu after Renderer; a choice saves the name and asks whether to restart; Yes closes the window with its settings saved, and `main` starts the program again once its instance lock is released.

**Tech Stack:** C++20, MSVC, DXGI 1.1, Direct3D 11/12/10.1, libobs, Qt 6 (`QMessageBox`, `QProcess::startDetached`), `tests/check.h`, the engine check, the self-test, the ui check, the live check.

**Spec:** `docs/superpowers/specs/2026-11-26-preferred-gpu-design.md` (binding; approved by the owner on 2026-11-26). Decisions this plan adds:

1. **The files.** The core file is `src/core/gpu_choice.{h,cpp}` (unit-tested in a new `tests/test_gpu_choice.cpp`), the enumeration and the start decision `src/engine/adapters.{h,cpp}` (in `yavcu_engine`, so the engine check can use them), the self-test's run on the other adapter `src/app/selftest_gpu.{h,cpp}`, the ui check's section `src/app/ui_check_gpu.cpp`.
2. **The submenu's access key.** The spec's text `Preferred &GPU` takes G, which `Frame &Generation` already has in the Video menu, and the ui check's existing line "every Video entry has an access key and no two share one" would fail (weakening it is not allowed). The entry is `&Preferred GPU` (the spec's words, the key on P, which no Video entry uses). The controller tells the owner; if the owner wants G, Frame Generation's key moves in a later change, not in this plan.
3. **Where the adapter is decided.** The engine starts in `RunViewer` before the main window exists (`src/app/viewer.cpp`), so "decided once at start" happens there, after the settings are loaded and before `engine.start`: `ChooseGpu(ListAdapters(), settings.gpu)` and `StartEngineOnGpu`. The windows do not decide anything: they take `engine_.adapterIndex()`.
4. **Automatic and the numbering.** Automatic is DXGI index 0, today's behaviour, and the fallback ("the first GPU") is DXGI index 0 too. The menu's numbers count the listed (non-software) adapters in DXGI order: `&1` is the first listed, which on the owner's PC is DXGI 0. A name is written with its surrounding spaces taken off (the settings file trims its values, so an untrimmed name would never be found again); a `&` in a name is doubled in the menu text. Entries from 10 on have no access key (`10 <name>`): `&1` to `&9` only (no PC of the owner's has more than two).
5. **The retry is in-process.** libobs can be started again in the same process after `obs_shutdown` (the first-run check runs `RunViewer`, engine start and stop included, five times in one process). `Engine::start` sets `videoErrorReason()` (the `VideoErrorText` of the failed `obs_reset_video`) when it failed at its graphics, which is before any plugin loads; `StartEngineOnGpu` starts again on DXGI 0 only then, and only when the chosen index was not 0. Each `start` opens the log again, so the failed start's log becomes `yavcu.previous.log` and the run's log names the retry (`preferred GPU ...: libobs could not start its graphics on it (...); started on the first GPU`).
6. **The adapter in use.** This libobs has no `gs_get_adapter_name`, so after a successful start the engine reads the DXGI adapter of libobs's Direct3D 11 device (`gs_get_device_obj` under `obs_enter_graphics`, `IDXGIDevice::GetAdapter`, its LUID) and finds it in `ListAdapters()` by LUID: `Engine::adapterName()` is that row's written name (the device's own description when the LUID is not listed). The checks compare it with the asked adapter, so they prove where libobs really runs.
7. **The question.** Main window only (the preview has no Renderer entry either; it follows). A choice compares the chosen entry's number (0 Automatic, 1, 2, ...) with the ticked one (`gpu_ticked_`, set at start from the saved name and on every choice): the same entry does nothing (no save, no question, no message). Another entry: `settings_.gpu` set, `scheduleSave()`, then the question. The box is `QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)`, posted with `QTimer::singleShot(0, ...)`, because a menu action's slot must not start a box's event loop (as the notices). A check's window (`checks_only_`) shows no box: it appends `"<title>: <text>"` to `gpuQuestionsForCheck()` at once and takes the answer set by `setGpuAnswerForCheck(bool yes)` (default No). No: `feedback(GpuNextStartMessage())`. Yes: `requestRestart()`; in a check's window that only counts `restartRequestsForCheck()` and does nothing else, so a check never restarts or closes anything.
8. **The restart.** `MainWindow::requestRestart()` sets `restart_requested_`, calls `saveNow()` and `close()` (whose `closeEvent` saves again with the preview's and filter windows' state). `RunViewer` gains `bool *restart` and sets it from `window.restartRequested()` after `app.exec()`. `main`'s viewer branch runs `RunViewer` inside a block that holds the `InstanceLock`, and after the block (the engine stopped, the mutex released) calls `QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1))` (the same command line; the working directory is set by the new process itself). If that fails, a box `QMessageBox::warning(nullptr, QApplication::applicationName(), "The program could not be started again. Start it again yourself to use the preferred GPU.")`.
9. **The notice.** `MainWindow::noteGpuNotice(const QString &text)`, called by `RunViewer` after `window.show()` (as `notePluginCrash`): once per run (`gpu_notice_noted_`); a check's window appends it to `noticesForCheck()`; otherwise it is queued with the other notices (`gpu_notice_pending_` in `queueOlderNotices` and `showOlderNotice`) and shown as `QMessageBox::warning(this, "Preferred GPU", text)`. Not saved: the spec wants it once per start.
10. **The status field.** The advanced status bar has no GPU field, so the renderer field of the status bar (`api_label_`, which gets the object name `rendererField`) carries the adapter: tooltip `GPU: <name>` and accessible description `Renderer, on the GPU <name>` (`engine_.adapterName()`), set once in `buildStatusBar` (the adapter does not change during a run). Its text stays the renderer, so `statusTexts()` and every check reading it are unchanged.
11. **The check-only overrides.** The ui check's engine was started by `main` before the check, so the missing-adapter path is checked by giving a check's window the decision `ChooseGpu` makes for a saved name that is not listed (`noteGpuNotice` with `decision.notice`, twice: recorded once) and by the window's tick (Automatic, the setting kept). The failed start is checked in the engine check with `Engine::failAdapterForCheck(dxgi_index)`, which makes `start`'s `obs_reset_video` on that adapter report `OBS_VIDEO_NOT_SUPPORTED` without calling libobs's video at all.
12. **The live check.** `--gpu <number|name>` is the first of the trailing flags (after the positional arguments, before `--renderer`), taken off last (after `--renderer`). A number is the menu's (0 Automatic, 1 to the count); anything else is a written name. An unknown one ends the program with exit code 2 before the engine starts (a live check must not quietly fall back). Every live run prints `gpu: <engine.adapterName()> (DXGI adapter <index>; asked: <the --gpu text, or automatic>)` and checks that the engine runs on the asked adapter.
13. **The self-test's other adapter.** Only in the `selftest` entry (Direct3D 11; `selftest-d3d12` and `selftest-d3d10` print that it is left out), after the main engine has stopped (one libobs per process): the first listed adapter whose DXGI index is not 0. A one-adapter PC prints that the run is skipped.

## Global Constraints

- Branch `plan-23-preferred-gpu` from `master` (Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, no warnings (`/W4`), LF, SPDX header (`GPL-2.0-or-later`) on new files; comments in full sentences. Nothing under `obs-studio/` is touched.
- Implementers never run the live or first-run check, never `run.bat` or the normal viewer, and never touch the user's settings (`yavcu.ini` beside the program), filters, markers or shader caches (`shader-cache`, `shader-cache-checks`). `run-check.ps1`'s refusals (exit 4 before anything starts) may be tried. A check must never restart the real program, close a window other than its own, or change the user's saved GPU: the ui check's windows have the check's own settings path, and a Yes in a check only counts (decision 7).
- The checks are silent by default (plan 22: `YAVCU_CHECK_SOUND=1` for real sound) and stay so; the new sections play no sound (the engine check's and the self-test's new engines run the silent test pattern under the existing `SilenceChecks`).
- Exact texts (the spec's, with decision 2's key): the submenu `&Preferred GPU` (object name `preferredGpu`), after the `renderer` submenu (`&Renderer`) and before `&Crop...`; its entries `&Automatic` (`gpuAutomatic`, the default) and `&1 <name>`, `&2 <name>`, ... (`gpu1`, `gpu2`, ...), checkable, one exclusive group, the tick on the saved choice (Automatic when the saved name is missing); its status tip `The graphics card the whole program uses: capture, scaling, frame generation and presenting. Takes effect when the program starts again.`; the question box's title `Preferred GPU`, text `Restart now to use <name>?` (Automatic: `Restart now to use the first GPU?`), buttons Yes (default) and No; the message `The preferred GPU is used at the next start.`; the notices `The preferred GPU <name> was not found; the first GPU is used.` and `The preferred GPU <name> could not start (<reason>); the first GPU is used.`; the field's tooltip `GPU: <name>` and accessible description `Renderer, on the GPU <name>`; the setting `[video] gpu=<name>` (empty or missing: Automatic; unknown values kept as they are), names `<name> #2`, `#3`, ... for the second and later of the same name. Live check `--gpu <number|name>` (before `--renderer`), `run-check.ps1 -Gpu`, its refusal `-Gpu applies to the live mode only and takes 0 (Automatic), a menu number or a GPU's name. The check was not started.`
- Do not weaken or remove a check. Lists of expected entries that grow by the new entry (the Video menu's) are updates, not weaker checks. Known flaky lines as in plans 16 to 22 (rerun once, report both): `engine`'s sound lines (`audio_monitor_init_wasapi: Failed to initialize: 8889000A`); in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line. A line of the other adapter's run that fails is reported with its figures (the integrated card is slower; the controller decides), not loosened.
- Time: `engine` takes about 49 s against ctest's 120 s, the self-test about 174 s against 240 s, the ui check about 258 s against 360 s. Each new section prints its own duration; the engine check's new section may add at most 25 s, the self-test's at most 30 s.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- Commands: `.\build.bat` (configure, build, the nine entries); build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure` with the entries `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`.

---

### Task 1: The names, the texts and the setting

**Files:** Create `src/core/gpu_choice.h`, `src/core/gpu_choice.cpp`, `tests/test_gpu_choice.cpp`. Modify `src/CMakeLists.txt` (the core list, after `core/renderer.h core/renderer.cpp`), `tests/CMakeLists.txt` (after `test_generator_quality.cpp`), `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`.

**Produces:** `struct AdapterRow { std::string name; }`; `AdapterNames`, `FindAdapter`, `PreferredGpuMenuText`, `PreferredGpuStatusTip`, `GpuAutomaticText`, `GpuEntryText`, `GpuEntryObjectName`, `GpuQuestionTitle`, `GpuRestartQuestion`, `GpuNextStartMessage`, `GpuMissingNotice`, `GpuStartFailedNotice`, `GpuFieldTip`, `GpuFieldDescription`; `Settings::gpu` (`QString`, `[video] gpu`).

- [ ] **Step 1:** `git switch -c plan-23-preferred-gpu`.
- [ ] **Step 2: Failing unit tests.** `tests/test_gpu_choice.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/gpu_choice.h"

using yavcu::AdapterNames;
using yavcu::AdapterRow;
using yavcu::FindAdapter;

TEST(gpu_names_are_the_descriptions_trimmed)
{
	const std::vector<std::string> names =
		AdapterNames({AdapterRow{"AMD Radeon RX 7900 XTX"}, AdapterRow{"  AMD Radeon(TM) Graphics \t"}});
	CHECK(names == std::vector<std::string>({"AMD Radeon RX 7900 XTX", "AMD Radeon(TM) Graphics"}));
	CHECK(AdapterNames({}).empty());
}

TEST(gpu_names_number_the_second_and_later_of_the_same_name)
{
	const std::vector<std::string> names =
		AdapterNames({AdapterRow{"Card"}, AdapterRow{"Other"}, AdapterRow{"Card "}, AdapterRow{"Card"}});
	CHECK(names == std::vector<std::string>({"Card", "Other", "Card #2", "Card #3"}));
}

TEST(gpu_find_by_written_name)
{
	const std::vector<std::string> names = {"Card", "Other", "Card #2"};
	CHECK_EQ(FindAdapter(names, "Card"), 0);
	CHECK_EQ(FindAdapter(names, "Other"), 1);
	CHECK_EQ(FindAdapter(names, "Card #2"), 2);
	CHECK_EQ(FindAdapter(names, ""), -1);       // Automatic
	CHECK_EQ(FindAdapter(names, "Card #3"), -1); // missing
	CHECK_EQ(FindAdapter(names, "card"), -1);    // names are compared exactly
	CHECK_EQ(FindAdapter({}, "Card"), -1);
}

TEST(gpu_menu_texts)
{
	CHECK(yavcu::PreferredGpuMenuText() == "&Preferred GPU");
	CHECK(yavcu::PreferredGpuStatusTip() == "The graphics card the whole program uses: capture, scaling, frame generation and "
						"presenting. Takes effect when the program starts again.");
	CHECK(yavcu::GpuAutomaticText() == "&Automatic");
	CHECK(yavcu::GpuEntryText(1, "AMD Radeon RX 7900 XTX") == "&1 AMD Radeon RX 7900 XTX");
	CHECK(yavcu::GpuEntryText(2, "AMD Radeon(TM) Graphics") == "&2 AMD Radeon(TM) Graphics");
	CHECK(yavcu::GpuEntryText(3, "R&D Card") == "&3 R&&D Card"); // a '&' of the name is shown, not an access key
	CHECK(yavcu::GpuEntryText(10, "Card") == "10 Card");        // no access key from 10 on
	CHECK(yavcu::GpuEntryObjectName(0) == "gpuAutomatic");
	CHECK(yavcu::GpuEntryObjectName(1) == "gpu1");
	CHECK(yavcu::GpuEntryObjectName(12) == "gpu12");
}

TEST(gpu_question_messages_and_notices)
{
	CHECK(yavcu::GpuQuestionTitle() == "Preferred GPU");
	CHECK(yavcu::GpuRestartQuestion("AMD Radeon(TM) Graphics") == "Restart now to use AMD Radeon(TM) Graphics?");
	CHECK(yavcu::GpuRestartQuestion("") == "Restart now to use the first GPU?");
	CHECK(yavcu::GpuNextStartMessage() == "The preferred GPU is used at the next start.");
	CHECK(yavcu::GpuMissingNotice("Card #2") == "The preferred GPU Card #2 was not found; the first GPU is used.");
	CHECK(yavcu::GpuStartFailedNotice("Card", "the graphics card does not support Direct3D 11") ==
	      "The preferred GPU Card could not start (the graphics card does not support Direct3D 11); the first GPU is used.");
	CHECK(yavcu::GpuFieldTip("Card") == "GPU: Card");
	CHECK(yavcu::GpuFieldDescription("Card") == "Renderer, on the GPU Card");
}
```

  `tests/test_settings.cpp`, two new tests in the file's style:
  - `settings_gpu_default_and_round_trip`: `Settings{}.gpu.isEmpty()`; a saved file with `s.gpu = "AMD Radeon(TM) Graphics #2"` holds `"gpu=AMD Radeon(TM) Graphics #2\n"` after `"[video]\n"` (`bytes.indexOf("gpu=") > bytes.indexOf("[video]\n")`) and reads back equal with no warning; a file written as `"[video]\nvsync=true\n"` (no `gpu` key) reads `gpu` empty with no warning; `"[video]\ngpu=A GPU that is not here\n"` reads that text unchanged with no warning (an unknown value is kept).
  - `settings_header_comment_names_the_gpu_key`: the `; [video] vsync:` line of a saved default file contains `gpu:`.
  Build only: fails (no header).
- [ ] **Step 3: The core file.** `src/core/gpu_choice.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Preferred GPU (plan 23), Lossless Scaling's name, so its advice carries over: the adapters' written names, the saved
// choice and every text of the submenu, its question and its notices. The adapters are listed by engine/adapters.h.
#pragma once
#include <string>
#include <vector>

namespace yavcu {

// One graphics adapter as DXGI lists it (software adapters left out), in DXGI order.
struct AdapterRow {
	std::string name; // DXGI_ADAPTER_DESC1::Description in UTF-8
};

// The written names, in list order: each name with its surrounding spaces taken off (the settings file trims its values); the
// second and later of the same name get " #2", " #3", ... These are what the menu shows and [video] gpu keeps.
std::vector<std::string> AdapterNames(const std::vector<AdapterRow> &rows);
// The index in names of the saved name, compared exactly; -1 for an empty saved name (Automatic) or one not in the list.
int FindAdapter(const std::vector<std::string> &names, const std::string &saved);

// The submenu: "&Preferred GPU" (plan decision 2) and its status tip.
std::string PreferredGpuMenuText();
std::string PreferredGpuStatusTip();
// "&Automatic"; an adapter's entry "&<number> <name>" (from 10 on "<number> <name>", without an access key), a '&' of the name
// doubled; the object names "gpuAutomatic" (number 0) and "gpu<number>".
std::string GpuAutomaticText();
std::string GpuEntryText(int number, const std::string &name);
std::string GpuEntryObjectName(int number);
// The question after a choice: the title "Preferred GPU", the text "Restart now to use <name>?" ("the first GPU" for an empty
// name, Automatic); the message after No.
std::string GpuQuestionTitle();
std::string GpuRestartQuestion(const std::string &name);
std::string GpuNextStartMessage();
// The notices at start, shown once per start as a pop-up.
std::string GpuMissingNotice(const std::string &name);
std::string GpuStartFailedNotice(const std::string &name, const std::string &reason);
// The renderer field's tooltip and accessible description (plan decision 10).
std::string GpuFieldTip(const std::string &name);
std::string GpuFieldDescription(const std::string &name);

} // namespace yavcu
```

  `src/core/gpu_choice.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gpu_choice.h"
#include <algorithm>

namespace yavcu {
namespace {

std::string Trimmed(const std::string &text)
{
	const size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(" \t\r\n");
	return text.substr(first, last - first + 1);
}

// A '&' of a name is shown as itself in a menu text.
std::string MenuEscaped(const std::string &name)
{
	std::string out;
	out.reserve(name.size());
	for (const char c : name) {
		out += c;
		if (c == '&')
			out += '&';
	}
	return out;
}

} // namespace

std::vector<std::string> AdapterNames(const std::vector<AdapterRow> &rows)
{
	std::vector<std::string> bases;
	std::vector<std::string> names;
	names.reserve(rows.size());
	for (const AdapterRow &row : rows) {
		const std::string base = Trimmed(row.name);
		const auto earlier = std::count(bases.begin(), bases.end(), base);
		names.push_back(earlier == 0 ? base : base + " #" + std::to_string(earlier + 1));
		bases.push_back(base);
	}
	return names;
}

int FindAdapter(const std::vector<std::string> &names, const std::string &saved)
{
	if (saved.empty())
		return -1;
	for (size_t i = 0; i < names.size(); ++i)
		if (names[i] == saved)
			return (int)i;
	return -1;
}

std::string PreferredGpuMenuText()
{
	return "&Preferred GPU";
}

std::string PreferredGpuStatusTip()
{
	return "The graphics card the whole program uses: capture, scaling, frame generation and presenting. Takes effect when the "
	       "program starts again.";
}

std::string GpuAutomaticText()
{
	return "&Automatic";
}

std::string GpuEntryText(int number, const std::string &name)
{
	return (number <= 9 ? "&" : "") + std::to_string(number) + " " + MenuEscaped(name);
}

std::string GpuEntryObjectName(int number)
{
	return number == 0 ? std::string("gpuAutomatic") : "gpu" + std::to_string(number);
}

std::string GpuQuestionTitle()
{
	return "Preferred GPU";
}

std::string GpuRestartQuestion(const std::string &name)
{
	return "Restart now to use " + (name.empty() ? std::string("the first GPU") : name) + "?";
}

std::string GpuNextStartMessage()
{
	return "The preferred GPU is used at the next start.";
}

std::string GpuMissingNotice(const std::string &name)
{
	return "The preferred GPU " + name + " was not found; the first GPU is used.";
}

std::string GpuStartFailedNotice(const std::string &name, const std::string &reason)
{
	return "The preferred GPU " + name + " could not start (" + reason + "); the first GPU is used.";
}

std::string GpuFieldTip(const std::string &name)
{
	return "GPU: " + name;
}

std::string GpuFieldDescription(const std::string &name)
{
	return "Renderer, on the GPU " + name;
}

} // namespace yavcu
```

- [ ] **Step 4: The setting.** `settings.h`, in `Settings` after `renderer`:

```cpp
	// Video > Preferred GPU (plan 23): the written name of the adapter the whole program uses (core/gpu_choice.h), taken at the
	// next start; empty: Automatic, the first adapter. A name that is not found is kept (the adapter may come back).
	QString gpu;
```

  `settings.cpp`: save, `[video]` after `renderer`: `put("gpu", s.gpu);`; load, after the renderer's lines: `s.gpu = r.text(QStringLiteral("video.gpu"), s.gpu); // plan 23: any text, kept as it is`. The header's `; [video] vsync:` line gains after the renderer's sentence: `gpu: the preferred GPU's name as Video > Preferred GPU writes it; empty: Automatic, the first GPU; used from the next start.` `VideoFieldsToPreview` and `VideoFieldsFromPreview` are not touched (the GPU is the whole program's, not a window's).
- [ ] **Step 5:** `unit` passes; full `.\build.bat` (every entry as before; known flaky lines rerun once). **Commit**: "Plan 23 task 1: the GPU names, texts and setting".

---

### Task 2: The adapter list, the engine on a chosen adapter, and the engine check

**Files:** Create `src/engine/adapters.h`, `src/engine/adapters.cpp`. Modify `src/CMakeLists.txt` (the engine list, after `engine/engine.h engine/engine.cpp`), `src/engine/engine.h`, `src/engine/engine.cpp`, `tests/engine_check.cpp`.

**Consumes:** `AdapterRow`, `AdapterNames`, `FindAdapter`, `GpuMissingNotice`, `GpuStartFailedNotice` (Task 1).
**Produces:** `struct DxgiAdapter`, `kFirstAdapter`, `ListAdapters()`, `OpenAdapter(uint32_t, IDXGIAdapter1 **)`, `struct GpuDecision`, `ChooseGpu(...)`, `StartEngineOnGpu(...)`; `Engine::setAdapter(uint32_t)`, `uint32_t Engine::adapterIndex() const`, `std::string Engine::adapterName() const`, `std::string Engine::videoErrorReason() const`, `void Engine::failAdapterForCheck(uint32_t)`.

- [ ] **Step 1: Failing engine check lines.** In `tests/engine_check.cpp`, after the leak line's check and before `folders_after`, a new `static void CheckEngineOnEachAdapter(const std::string &temp)` (its own log `yavcu-engine-check-gpu.log` and plugin config folder `yavcu-engine-check\plugin_config`, so the lines before it read the main log as before), printing its duration on its last line:
  - `ListAdapters()` printed: `adapters: N` and one line per row `  <number> <written name> (DXGI <index>)`; `Check(!list.empty() && list[0].dxgi_index == 0, "DXGI lists the first adapter as a hardware adapter")`; on a one-adapter PC the line `one adapter: the other adapter's lines below run on it alone` (printed, not judged).
  - For each row: a new `yavcu::Engine`, `setAdapter(row.dxgi_index)`, `start`; checks `"the engine starts on adapter <n> (<name>)"`, `"the engine reports adapter <n> as the one libobs runs on (<adapterName()>)"` (`adapterName() == row.written_name` and `adapterIndex() == row.dxgi_index`); `setTestPattern(640, 360, 30)`, `setCanvasSize(640, 360)`, wait (at most 3 s) for `tap().handoffs() >= 30` while popping the queue, serials rising: `"on adapter <n> the test pattern's frames arrive through the frame tap (<count> in 3 s, in order)"`; then a Direct3D 11 device made on that adapter (`OpenAdapter`, `D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, ...)`) opens the ring's first handle with `ID3D11Device1::OpenSharedResource1`: `"on adapter <n> a device of the same adapter opens the frame tap's shared texture"`; `clearCapture`, `stop`; the log's leak line `": 0"`: `"the engine on adapter <n> stops with no memory leak"`.
  - The failed start (two adapters or more; one adapter: printed as skipped): `Engine e; e.failAdapterForCheck(list[1].dxgi_index);` `GpuDecision d = ChooseGpu(list, list[1].written_name);` `StartEngineOnGpu(e, d, ...)`: true, `notice == GpuStartFailedNotice(list[1].written_name, "the graphics card does not support Direct3D 11")`, `e.adapterIndex() == 0`, `e.adapterName() == list[0].written_name`: `"a chosen adapter whose graphics cannot start: the engine starts again on the first adapter with its notice"`; the log has the line `preferred GPU <name>: libobs could not start its graphics on it`; stopped.
  - The decision: `ChooseGpu(list, "")` (DXGI 0, the first row's name, no notice), `ChooseGpu(list, "YAVCU check: a GPU that is not there")` (DXGI 0, `notice == GpuMissingNotice("YAVCU check: a GPU that is not there")`), and for each row `ChooseGpu(list, row.written_name)` (that row's index, no notice): one check `"the start decision: Automatic and a missing name give the first adapter (the missing one with its notice), a listed name gives that adapter"`.
  Build: fails.
- [ ] **Step 2: The list and the decision.** `src/engine/adapters.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The graphics adapters (plan 23): DXGI's list without software adapters, the start decision from [video] gpu, and the engine's
// start on the chosen adapter with its fallback to the first one (core/gpu_choice.h holds the names and texts).
#pragma once
#include <dxgi.h>
#include <cstdint>
#include <string>
#include <vector>
#include "core/gpu_choice.h"

namespace yavcu {

class Engine;
struct PluginLoadOptions;

// DXGI's first adapter: Automatic, and the adapter a missing or failing choice falls back to.
constexpr uint32_t kFirstAdapter = 0;

struct DxgiAdapter {
	AdapterRow row;
	uint32_t dxgi_index = 0;  // IDXGIFactory1::EnumAdapters1's index (libobs's ovi.adapter, the output devices')
	uint64_t luid = 0;        // DXGI_ADAPTER_DESC1::AdapterLuid, high part first
	std::string written_name; // AdapterNames(): the menu's and the settings' name
};

// IDXGIFactory1::EnumAdapters1 in order, leaving out DXGI_ADAPTER_FLAG_SOFTWARE; empty when DXGI fails.
std::vector<DxgiAdapter> ListAdapters();
// The adapter of that DXGI index (a reference the caller releases); false when there is none.
bool OpenAdapter(uint32_t dxgi_index, IDXGIAdapter1 **adapter);

struct GpuDecision {
	uint32_t dxgi_index = kFirstAdapter;
	std::string name;   // the written name of the adapter decided on (the first row's for Automatic)
	std::string notice; // GpuMissingNotice when the saved name is not listed; empty otherwise
};
// The adapter for the saved [video] gpu: empty: the first; a listed written name: that one; any other: the first, with the
// missing notice.
GpuDecision ChooseGpu(const std::vector<DxgiAdapter> &adapters, const std::string &saved);

// Engine::start on gpu.dxgi_index. When libobs cannot start its graphics there (Engine::videoErrorReason) and that is not the
// first adapter, the engine starts again on the first one in the same run and *notice is GpuStartFailedNotice; else *notice is
// gpu.notice. False (with *error) when the engine did not start at all.
bool StartEngineOnGpu(Engine &engine, const GpuDecision &gpu, const std::string &log_path, const std::string &plugin_config_dir,
		      std::string *error, const PluginLoadOptions *plugins, std::string *notice);

} // namespace yavcu
```

  `src/engine/adapters.cpp`: `ListAdapters` with `CreateDXGIFactory1`, `EnumAdapters1(i, ...)` until it fails, `GetDesc1`, the software flag skipped, the description converted with `WideCharToMultiByte(CP_UTF8, ...)`, the luid `((uint64_t)(uint32_t)desc.AdapterLuid.HighPart << 32) | desc.AdapterLuid.LowPart`, then `AdapterNames` over the rows into `written_name`. `ChooseGpu`:

```cpp
GpuDecision ChooseGpu(const std::vector<DxgiAdapter> &adapters, const std::string &saved)
{
	GpuDecision decision;
	for (const DxgiAdapter &a : adapters)
		if (a.dxgi_index == kFirstAdapter)
			decision.name = a.written_name;
	if (saved.empty())
		return decision;
	std::vector<std::string> names;
	for (const DxgiAdapter &a : adapters)
		names.push_back(a.written_name);
	const int found = FindAdapter(names, saved);
	if (found < 0) {
		decision.notice = GpuMissingNotice(saved);
		return decision;
	}
	decision.dxgi_index = adapters[(size_t)found].dxgi_index;
	decision.name = names[(size_t)found];
	return decision;
}
```

  `StartEngineOnGpu`:

```cpp
bool StartEngineOnGpu(Engine &engine, const GpuDecision &gpu, const std::string &log_path, const std::string &plugin_config_dir,
		      std::string *error, const PluginLoadOptions *plugins, std::string *notice)
{
	*notice = gpu.notice;
	engine.setAdapter(gpu.dxgi_index);
	if (engine.start(log_path, plugin_config_dir, error, plugins))
		return true;
	const std::string reason = engine.videoErrorReason();
	if (gpu.dxgi_index == kFirstAdapter || reason.empty())
		return false; // not a graphics failure on a chosen adapter: the first adapter would not help
	engine.setAdapter(kFirstAdapter);
	if (!engine.start(log_path, plugin_config_dir, error, plugins))
		return false;
	*notice = GpuStartFailedNotice(gpu.name, reason);
	engine.log("preferred GPU " + gpu.name + ": libobs could not start its graphics on it (" + reason +
		   "); started on the first GPU");
	return true;
}
```

- [ ] **Step 3: The engine.** `engine.h`, public after `start`/`stop`:

```cpp
	// Plan 23: the DXGI adapter libobs renders on (ovi.adapter, also at every canvas change), set before start and kept across
	// stop and start; kFirstAdapter (0, today's adapter) by default. The windows give the same index to their output stage.
	void setAdapter(uint32_t dxgi_index);
	uint32_t adapterIndex() const;
	// After a start: the written name (core/gpu_choice.h) of the adapter libobs's Direct3D 11 device is on, found by its LUID in
	// ListAdapters() (the device's own description when it is not listed); empty before the first start.
	std::string adapterName() const;
	// After a failed start: why libobs could not start its graphics (as "the graphics card does not support Direct3D 11"); empty
	// when the start failed elsewhere or did not fail.
	std::string videoErrorReason() const;
	// Checks: start's obs_reset_video on this DXGI index reports OBS_VIDEO_NOT_SUPPORTED without libobs being asked; UINT32_MAX
	// (the default) for none.
	void failAdapterForCheck(uint32_t dxgi_index);
```

  `engine.cpp`: `ResetVideo(uint32_t width, uint32_t height, uint32_t adapter)` sets `ovi.adapter = adapter;`, called with `d->adapter` in `start` and both calls of `setCanvasSize`; `Impl` gains `uint32_t adapter = 0; uint32_t fail_adapter = UINT32_MAX; std::string adapter_name; std::string video_error_reason;`. In `start`: `d->video_error_reason.clear();` at the top; `const int video = d->adapter == d->fail_adapter ? OBS_VIDEO_NOT_SUPPORTED : ResetVideo(d->canvas_w, d->canvas_h, d->adapter);`, on failure `d->video_error_reason = VideoErrorText(video);` before `fail(...)` (the error text unchanged); on success `d->adapter_name = ObsAdapterName();` and the log line `graphics adapter: <name> (DXGI <index>)`. `ObsAdapterName()` in the anonymous namespace: `obs_enter_graphics()`, `gs_get_device_obj()` as `ID3D11Device *`, `obs_leave_graphics()`, `QueryInterface` for `IDXGIDevice`, `GetAdapter`, `GetDesc`, its LUID matched in `ListAdapters()` (decision 6). Includes `<d3d11.h>`, `<dxgi.h>`, `<wrl/client.h>`, `"engine/adapters.h"`.
- [ ] **Step 4:** `engine` (the new section on both adapters; every existing line as before; the sound line is the known flaky one), `unit`; full `.\build.bat`. Put the adapters, the frames per adapter and the section's duration in the report. **Commit**: "Plan 23 task 2: the adapter list and the engine on the chosen adapter".

---

### Task 3: The output on the engine's adapter, the start decision, and the self-test on the other adapter

**Files:** Create `src/app/selftest_gpu.h`, `src/app/selftest_gpu.cpp`. Modify `src/output/d3d11_output_device.h`, `.cpp`, `src/output/d3d12_output_device.h`, `.cpp`, `src/output/d3d10_output_device.h`, `.cpp`, `src/output/d3d11_presenter.h`, `.cpp`, `src/ui/main_window.cpp`, `src/ui/preview_window.cpp`, `src/app/viewer.h`, `src/app/viewer.cpp`, `src/app/selftest.cpp`, `src/app/selftest_common.h`, `src/app/selftest_framegen.h`, `src/app/selftest_framegen.cpp`, `src/CMakeLists.txt` (the app list, after `app/selftest_driver.h app/selftest_driver.cpp`).

**Consumes:** Task 2's `ListAdapters`, `OpenAdapter`, `ChooseGpu`, `StartEngineOnGpu`, `Engine::setAdapter`, `adapterIndex`, `adapterName`.
**Produces:** `explicit D3D11OutputDevice(uint32_t adapter = 0)`, the same for `D3D12OutputDevice` and `D3D10OutputDevice`; `explicit D3D11Presenter(uint32_t adapter = 0)`; `ViewerReport::gpu_notice` (`QString`); `int RunViewer(QApplication &, const ViewerOptions &, ViewerReport *, bool *restart = nullptr)`; `void CheckOtherAdapter(HINSTANCE instance)`; `void CheckGeneratorBenchOn(IDXGIAdapter1 *adapter, const std::string &name)`; `selftest::CheckPresentedPicture` declared in `selftest_common.h`.

- [ ] **Step 1: Failing self-test lines.** `selftest_gpu.cpp`, `CheckOtherAdapter(wc.hInstance)` called in `RunSelfTest` right after the main `engine.stop()` and before `DestroyWindow(hwnd)`, only when `renderer == Renderer::D3D11` (else the line `the run on the other adapter is left out of this run`). It prints the adapters as the engine check does; with no listed adapter whose DXGI index is not 0, `the run on the other adapter is skipped: this PC has one adapter` and returns. Else, on that adapter:
  - `Engine other; other.setAdapter(row.dxgi_index);` started with the log `yavcu-selftest-gpu.log` and the plugin config `yavcu-selftest\plugin_config`: `"the engine starts on the other adapter (<name>)"`, `"the engine runs on the other adapter (<adapterName()>)"`.
  - Its own window (as `CheckRecovery` makes one, `WS_EX_NOACTIVATE`, 640 by 360) and `OutputStage stage(other.tap(), std::make_unique<D3D11Presenter>(row.dxgi_index))`: `"the output starts on the other adapter"`; the 30 fps pattern at 640x360, 500 ms to settle, then 3 seconds with display timing: the same lines and limits as the first 3 seconds of the main run, prefixed `on the other adapter, ` ("about 90 frames are handed off in 3 seconds", "at least 75 frames are presented in 3 seconds", "at most 5 frames are dropped", "no frame is counted twice"), `LossLine` and `DisplayLine` with the period `3 seconds at 30 fps on the other adapter`; `CheckPresentedPicture(stage)` (the picture's lines, judged as on the first adapter); stage stopped, capture cleared, engine stopped.
  - `CheckGeneratorBenchOn(adapter, name)` (`selftest_framegen.cpp`): a `GenBench` on that adapter (`init(&error, adapter)`), `MakeScenes`, then the bar at t = 0.5 as `CheckQualitySettings`' 100 % line (`BarEdges` against `kBarX + kBarStep * 0.5`, within 1 pixel at both edges; judged: `"on the other adapter the moving bar is at its place at t = 0.5 within 1 pixel at both edges"`) and the time of a made frame with its pair's fields (`timedRuns`, pair key 0, the pan) printed `generator bench on the other adapter (<name>): a made frame with its pair's fields takes min %.3f ms (median %.3f, max %.3f of %zu) (printed, not judged)`; the shaders' compile time printed.
  - The section's duration printed on its last line.
  Build: fails.
- [ ] **Step 2: The devices and the presenter.** Each output device gains `explicit <Device>(uint32_t adapter = 0) : adapter_(adapter) {}` and `uint32_t adapter_ = 0; // the DXGI index (plan 23): libobs's adapter, which the shared textures need`; `create` calls `factory->EnumAdapters1(adapter_, &adapter)` (its failure text `No graphics adapter was found at that index`); the comments "libobs renders on adapter 0" become "libobs renders on the engine's adapter (Engine::adapterIndex, plan 23); shared textures need the same adapter", also in `d3d11_output_device.h`'s class comment. `D3D11Presenter`: `explicit D3D11Presenter(uint32_t adapter = 0) : adapter_(adapter) {}`, the member `uint32_t adapter_ = 0; // the DXGI index every output device is made on (plan 23)`, and `init` makes `D3D10OutputDevice(adapter_)`, `D3D12OutputDevice(adapter_)` and `D3D11OutputDevice(adapter_)`. `GenBench::init(std::string *error, IDXGIAdapter1 *adapter = nullptr)`: with an adapter, `D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, ...)`; without, as today.
- [ ] **Step 3: The windows.** `main_window.cpp`: `std::make_unique<D3D11Presenter>(engine_.adapterIndex())`; `preview_window.cpp` the same with its `engine_`. Nothing else in the stage changes: the frame tap shares from libobs's device, and the scaling chain, the generator and AMF FRC use the presenter's device.
- [ ] **Step 4: The start decision.** `viewer.cpp`, replacing the bare `engine.start(...)`:

```cpp
	// Plan 23: the adapter is decided once, before the engine starts and before any window exists; the windows take it from the
	// engine. A missing or failing preferred GPU falls back to the first one, with a notice shown once after the window.
	const std::vector<yavcu::DxgiAdapter> adapters = yavcu::ListAdapters();
	const yavcu::GpuDecision gpu = yavcu::ChooseGpu(adapters, settings.gpu.toStdString());
	std::string gpu_notice;
	if (!yavcu::StartEngineOnGpu(engine, gpu, log_path.toStdString(),
				     folder.filePath(QStringLiteral("plugin_config")).toStdString(), &error, &plugin_options,
				     &gpu_notice)) {
```

  (the failure branch unchanged). After `window.show()` and the plugin and filter notices: `if (!gpu_notice.empty()) window.noteGpuNotice(QString::fromStdString(gpu_notice));` (declared in `main_window.h` in this task, beside `notePluginCrash`; here a stub in `main_window_notices.cpp` that appends to `notices_for_check_` in a check's window and writes the text to the engine's log otherwise, replaced in Task 4). `ViewerReport` gains `QString gpu_notice; // the GPU notice given to the window (plan 23); empty: none` set from it. `RunViewer` gains `bool *restart` (default `nullptr`, unused until Task 4; set to false here).
- [ ] **Step 5:** `selftest` (the new section on the integrated adapter; every existing line as before; known flaky lines rerun once), `selftest-d3d12`, `selftest-d3d10` (they print that the run is left out), `ui` (unchanged: the check's engine is on DXGI 0), `engine`, `unit`; full `.\build.bat`. Put the other adapter's figures (frames, delay, the bar, the generator time) and the section's and the self-test's durations in the report. **Commit**: "Plan 23 task 3: the output on the engine's adapter, the start decision, the self-test on the other adapter".

---

### Task 4: The submenu, the question, the restart, the notice and the field

**Files:** Create `src/app/ui_check_gpu.cpp`. Modify `src/ui/main_window.h`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_video.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/main_window_status.cpp`, `src/app/viewer.cpp`, `src/app/main.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_video.cpp`, `src/CMakeLists.txt` (the ui check list, after `app/ui_check_quality.cpp`).

**Consumes:** Task 1's texts and `Settings::gpu`; Task 2's `ListAdapters`, `ChooseGpu`, `Engine::adapterName`; Task 3's `RunViewer(..., bool *restart)`.
**Produces:** `MainWindow::applyPreferredGpu(int number)`, `void requestRestart()`, `bool restartRequested() const`, `void noteGpuNotice(const QString &text)`, the check hooks `void setGpuAnswerForCheck(bool yes)`, `QStringList gpuQuestionsForCheck() const`, `int restartRequestsForCheck() const`; `uicheck::CheckPreferredGpu(yavcu::Engine &, MainWindow &)`, `uicheck::CheckGpuRestored(yavcu::Engine &, const yavcu::Settings &, const QString &folder)`.

- [ ] **Step 1: Failing ui lines** (`ui_check_gpu.cpp`, declared in `ui_check_sections.h`; `CheckPreferredGpu(engine, window)` called in `ui_check.cpp` right after `CheckRenderer(window)`, `CheckGpuRestored(engine, settings, temp.path())` right after `CheckRendererRestored`; each prints its duration):
  1. The place: in `videoMenu`'s actions the `renderer` menu's `menuAction()` is directly followed by the `preferredGpu` menu's; title `&Preferred GPU`, `statusTip()` exact; the adapters printed (`ListAdapters()`, number, written name, DXGI index); its entries exactly `gpuAutomatic` then `gpu1` to `gpuN` (N the list's size), texts `&Automatic` and `GpuEntryText(n, written_name)`, all checkable, one exclusive group; `UniqueKeys(EntryTexts(*menu))` (A, 1, 2, ...); `gpuAutomatic` ticked and `window.settings().gpu` empty.
  2. The field: the `rendererField` label's `toolTip()` is `GpuFieldTip(engine.adapterName())` and its `accessibleDescription()` `GpuFieldDescription(engine.adapterName())`; `engine.adapterName()` is the written name of DXGI 0's row (the check's engine is on Automatic); its text is still the renderer (`statusTexts()[3] == "Direct3D 11"`).
  3. The preview (opened with `previewWindow`, closed after): no `preferredGpu` in it.
  4. A choice answered No (the default): `clearMessagesForCheck()`, `gpu1` triggered: `gpuQuestionsForCheck()` exactly `Preferred GPU: Restart now to use <gpu1's name>?`, `messagesForCheck()` exactly `The preferred GPU is used at the next start.`, `settings().gpu` that name, `gpu1` ticked, `restartRequestsForCheck() == 0`, the engine's adapter unchanged, the window shown.
  5. The ticked entry chosen again (`gpu1`): no new question, no message, the setting unchanged.
  6. Yes (two adapters or more; one adapter: printed as skipped): `setGpuAnswerForCheck(true)`, `gpu2` triggered: the question `Preferred GPU: Restart now to use <gpu2's name>?`, `restartRequestsForCheck() == 1`, no message, `settings().gpu` gpu2's name, the window still shown and its stage presenting (the `presented` count grows over 500 ms): `"Yes in a check's window counts the restart and restarts nothing"`; `setGpuAnswerForCheck(false)`.
  7. Back to Automatic: `gpuAutomatic` triggered: the question `Preferred GPU: Restart now to use the first GPU?`, the message, `settings().gpu` empty, `gpuAutomatic` ticked. The section leaves Automatic and the answer No.
  8. `CheckGpuRestored`: a window (as `CheckRendererRestored` makes one) started with `gpu` = the second row's written name (the first row's on a one-adapter PC): its entry ticked, no notice; a window started with `gpu = "YAVCU check: a GPU that is not there"`: `gpuAutomatic` ticked, `settings().gpu` kept as given; `const GpuDecision d = ChooseGpu(ListAdapters(), "YAVCU check: a GPU that is not there")`, `noteGpuNotice(d.notice)` twice: `noticesForCheck()` holds `The preferred GPU YAVCU check: a GPU that is not there was not found; the first GPU is used.` exactly once (decision 11). Both closed.
  `ui_check_video.cpp`: `CheckVideoMenu`'s expected list gains `Preferred GPU` after `Renderer` (and its line's text says so); the unique-key line stays as it is (decision 2). Build: fails.
- [ ] **Step 2: The submenu.** `main_window_menus.cpp`, after the Renderer loop:

```cpp
	// Plan 23: Video > Preferred GPU, the main window's only (the preview uses the engine's adapter too). Taken at the next start.
	QMenu *gpu_menu = video->addMenu(QString::fromStdString(PreferredGpuMenuText()));
	gpu_menu->setObjectName(QStringLiteral("preferredGpu"));
	gpu_menu->setStatusTip(QString::fromStdString(PreferredGpuStatusTip()));
	QActionGroup *gpu_group = new QActionGroup(gpu_menu);
	gpu_group->setExclusive(true);
	gpu_names_.clear();
	for (const DxgiAdapter &a : ListAdapters())
		gpu_names_.push_back(a.written_name);
	const int saved = FindAdapter(gpu_names_, settings_.gpu.toStdString());
	gpu_ticked_ = saved + 1; // 0: Automatic, also for a saved name that is missing
	for (int number = 0; number <= (int)gpu_names_.size(); ++number) {
		const QString text = number == 0 ? QString::fromStdString(GpuAutomaticText())
						 : QString::fromStdString(GpuEntryText(number, gpu_names_[(size_t)number - 1]));
		QAction *choice = gpu_menu->addAction(text);
		choice->setObjectName(QString::fromStdString(GpuEntryObjectName(number)));
		choice->setCheckable(true);
		choice->setChecked(number == gpu_ticked_);
		gpu_group->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, number] { applyPreferredGpu(number); });
	}
```

  (`main_window_menus.cpp` and `main_window_video.cpp` include `"core/gpu_choice.h"` and `"engine/adapters.h"`; `main_window_video.cpp` also `<QMessageBox>` and `<QTimer>`.) `main_window.h`: the members `std::vector<std::string> gpu_names_; // the written names, menu order (plan 23)`, `int gpu_ticked_ = 0; // the ticked entry: 0 Automatic, else its number`, `bool gpu_answer_yes_for_check_ = false;`, `QStringList gpu_questions_for_check_;`, `int restart_requests_for_check_ = 0;`, `bool restart_requested_ = false;`, `bool gpu_notice_noted_ = false;`, `QString gpu_notice_pending_;` and the functions of Produces.
- [ ] **Step 3: The choice, the question and the restart.** `main_window_video.cpp`:

```cpp
// Video > Preferred GPU (plan 23, plan decision 7): another entry is saved and the question follows; the ticked one does nothing.
void MainWindow::applyPreferredGpu(int number)
{
	if (number < 0 || number > (int)gpu_names_.size() || number == gpu_ticked_)
		return;
	gpu_ticked_ = number;
	const std::string name = number == 0 ? std::string() : gpu_names_[(size_t)number - 1];
	settings_.gpu = QString::fromStdString(name);
	scheduleSave();
	const QString title = QString::fromStdString(GpuQuestionTitle());
	const QString text = QString::fromStdString(GpuRestartQuestion(name));
	auto answer = [this](bool yes) {
		if (yes)
			requestRestart();
		else
			feedback(QString::fromStdString(GpuNextStartMessage()));
	};
	if (checks_only_) {
		gpu_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		answer(gpu_answer_yes_for_check_);
		return;
	}
	// Posted: a menu action's slot must not start the box's event loop.
	QTimer::singleShot(0, this, [this, title, text, answer] {
		if (closing_)
			return;
		answer(QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) ==
		       QMessageBox::Yes);
	});
}

void MainWindow::requestRestart()
{
	if (checks_only_) {
		++restart_requests_for_check_; // a check never restarts or closes anything
		return;
	}
	restart_requested_ = true;
	saveNow();
	close(); // closeEvent saves again with the preview's and the filter windows' state; main starts the program again
}
```

  `viewer.cpp`: after `result = app.exec();`: `if (restart) *restart = window.restartRequested();`. `main.cpp`, the viewer branch: the lock, the data folder and `RunViewer` move into an inner block; after it:

```cpp
		bool restart = false;
		int code = 0;
		{
			const InstanceLock lock(3000);
			// ... the lock's box, the shader cache folder, the options and the data folder as before ...
			code = RunViewer(app, options, nullptr, &restart);
		}
		// Plan 23: Video > Preferred GPU's Yes. After the engine has stopped and the instance lock is released, so the new
		// instance neither waits for nor meets this one.
		if (restart && !QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1)))
			QMessageBox::warning(nullptr, QApplication::applicationName(),
					     QStringLiteral("The program could not be started again. Start it again yourself to use the "
							    "preferred GPU."));
		return code;
```

  (`#include <QProcess>`).
- [ ] **Step 4: The notice and the field.** `main_window_notices.cpp` (replacing Task 3's stub):

```cpp
void MainWindow::noteGpuNotice(const QString &text)
{
	// Plan 23: once per start, as a pop-up; not saved (a missing or failing GPU is told at every start).
	if (text.isEmpty() || gpu_notice_noted_)
		return;
	gpu_notice_noted_ = true;
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	gpu_notice_pending_ = text;
	queueOlderNotices();
}
```

  `queueOlderNotices`' condition gains `gpu_notice_pending_.isEmpty() &&`; `showOlderNotice` gains, after the renderer fallback's branch: `else if (!gpu_notice_pending_.isEmpty()) { const QString text = gpu_notice_pending_; gpu_notice_pending_.clear(); QMessageBox::warning(this, QString::fromStdString(GpuQuestionTitle()), text); }`. `main_window_status.cpp`, after `api_label_ = make(tr("Renderer"));`:

```cpp
	// Plan 23: the adapter in use, on the renderer field (the advanced bar has no GPU field); its text stays the renderer.
	api_label_->setObjectName(QStringLiteral("rendererField"));
	api_label_->setToolTip(QString::fromStdString(GpuFieldTip(engine_.adapterName())));
	api_label_->setAccessibleDescription(QString::fromStdString(GpuFieldDescription(engine_.adapterName())));
```

  The check hooks in `main_window.h`: `void setGpuAnswerForCheck(bool yes) { gpu_answer_yes_for_check_ = yes; }`, `QStringList gpuQuestionsForCheck() const { return gpu_questions_for_check_; }`, `int restartRequestsForCheck() const { return restart_requests_for_check_; }`, `bool restartRequested() const { return restart_requested_; }`.
- [ ] **Step 5:** `ui` (the new section and every existing line; known flaky lines rerun once), `unit`, `selftest`; full `.\build.bat`. **Commit**: "Plan 23 task 4: Video > Preferred GPU, its question, the restart and the notice".

---

### Task 5: The live check's GPU, HANDOFF

**Files:** Modify `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`.

**Consumes:** `ListAdapters`, `FindAdapter`, `Engine::setAdapter`, `adapterName`, `adapterIndex` (Tasks 1, 2).

- [ ] **Step 1: The flag.** `main.cpp`, after the `--renderer` block (it is taken off last, decision 12):

```cpp
	// --gpu <number|name> (plan 23): only with --live-check, after the positional arguments and before --renderer (the order on
	// the command line: --gpu, --renderer, --fullscreen, --flow-scale, --performance, --limit, --preview, --sync-test); taken off
	// here, after --renderer. The number is Video > Preferred GPU's (0 Automatic); anything else is a written name.
	std::string gpu_text;
	bool gpu_given = false;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--gpu") {
		gpu_text = QString::fromLocal8Bit(argv[argc - 1]).toStdString();
		gpu_given = true;
		argc -= 2;
	}
```

  and, after `SetWorkingDirectoryToExe()` and before the check's `engine.start`, for a live check with `--gpu`: `const std::vector<yavcu::DxgiAdapter> adapters = yavcu::ListAdapters();` the number (digits only, at most 2) or `FindAdapter` of the written names plus 1; a value outside 0 to the count: `std::fprintf(stderr, "The GPU %s is not 0 (Automatic), a number from 1 to %zu or the name of a GPU.\n", ...)`, the adapters listed (`  <n> <name>`), `PrintUsage()`, `return 2`; else `engine.setAdapter(number == 0 ? yavcu::kFirstAdapter : adapters[number - 1].dxgi_index)`, `options.gpu_name = number == 0 ? QString() : <the written name>`, `options.gpu_asked = gpu_given ? QString::fromStdString(gpu_text) : QStringLiteral("automatic")`, `options.gpu_number = number`. The usage line gains `[--gpu <number|name>]` before `[--renderer d3d10|d3d11|d3d12]`. `UiCheckOptions` gains `QString gpu_name;`, `QString gpu_asked = QStringLiteral("automatic");` and `int gpu_number = 0;` (comment: "Live only: Video > Preferred GPU (Settings::gpu, plan 23); the engine was started on it by main"). `ui_check.cpp`: in the live settings block `settings.gpu = options.gpu_name;`; in every live run the line `gpu: <engine.adapterName()> (DXGI adapter <engine.adapterIndex()>; asked: <options.gpu_asked>)` and `Check(<the engine's adapter name is the asked entry's written name, the first row's for 0>, "the engine runs on the GPU asked for")`, and the window's `preferredGpu` tick is the asked entry (`gpu<n>`, `gpuAutomatic` for 0).
  `run-check.ps1`: the parameter `[string]$Gpu = '',`; `$gpuGiven = $PSBoundParameters.ContainsKey('Gpu')`; the refusal (exit 4) `-Gpu applies to the live mode only and takes 0 (Automatic), a menu number or a GPU's name. The check was not started.` when given outside the live mode or empty; the arguments, after the positional ones and before `--renderer` (in both places the script builds them): `if ($gpuGiven) { $arguments += '--gpu'; $arguments += $Gpu }`, a name with spaces passed as `-Window`'s text is; the header's usage lines (`... -Mode live ... [-Gpu <number|name>]`: the GPU the whole program uses, as Video > Preferred GPU's number, 0 Automatic, or a written name; the report prints `gpu: ...`; the new order on the command line) and the exit code 4 list name it. Try only the refusals (`-Mode ui -Gpu 2`, `-Mode selftest -Gpu 1`, `-Mode live -Gpu ''`: exit 4, nothing started).
- [ ] **Step 2: HANDOFF** (Edit tool; then a `python -I` byte check of the changed lines: LF only, no stray byte):
  - The state lines at the top: plan 23 built on `plan-23-preferred-gpu`, not merged.
  - A "Plan 23 (preferred GPU)" paragraph before plan 20's: branch, spec, plan, what the owner gets (the submenu with its texts, the access key P and why, decision 2; the question, the restart, the message; the notices; the field's tooltip and description; `[video] gpu`), how it works (decisions 3 to 8: the decision before the engine starts, Automatic as DXGI 0, the retry in the same run, the adapter read back from libobs's device, the output devices' index, the restart after the lock), the checks (unit; the engine check on each adapter with its frames and the failed-start fallback; the self-test's run on the other adapter with its figures from the real run; the ui section; the live flag), the final build figures from the real run.
  - Check modes (`--live-check`'s description): `--gpu` in the order of Step 1, the `gpu:` line.
  - "For the owner to check", owner step 63 (the spec's words): "Preferred GPU (plan 23): choose the integrated card (Video > Preferred GPU > 2 AMD Radeon(TM) Graphics, Alt+D, P, 2), restart, check the picture, the sound and frame generation; then choose Automatic (Alt+D, P, A) and restart." with what to listen for: the question box (Yes restarts at once; No gives the message), the status bar's renderer field read by the screen reader with its description naming the GPU.
  - "## Live runs of plan 23 (for the controller)": with the console on and its picture moving, the sound on, `-Display 1`: `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Gpu 2 -Report build\plan23\live-gpu2-adaptive.txt` and the same with `-Gpu 1` (`live-gpu1-adaptive.txt`) and `-Gpu 0` (`live-gpu0-adaptive.txt`): compare the `gpu:` line, the delay to the screen, the generator time per made frame and the sound's offset across the three; `-Gpu 2` with `-FrameGen always` (AMD's x2 on the integrated card, `live-gpu2-x2.txt`), with `-FrameGen off -Renderer d3d12` and `-Renderer d3d10` (`live-gpu2-d3d12.txt`, `live-gpu2-d3d10.txt`), and once by name, `-Gpu 'AMD Radeon(TM) Graphics' -FrameGen off` (`live-gpu-name.txt`); look at the saved picture beside each report; `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan23\first-run.txt` (its windows start on Automatic: no GPU notice expected).
  - Known limits (the spec's three and this plan's): with the display connected to the other adapter, Windows copies each presented frame across adapters (some delay), and Driver frame generation (AFMF) and the driver's own fullscreen belong to the display's adapter; game capture of a game drawing on the other adapter uses OBS's slower shared-memory capture; AMD's frame rate conversion needs an AMD adapter (both are AMD on the owner's PC); entries from 10 on have no access key; the failed start's log is kept as `yavcu.previous.log` (the run's own log replaces the previous run's); separate adapters for capture and scaling, and a change without a restart, are not built.
  - "Next plans": plan 23 built (branch, awaiting merge, its live runs and owner step 63); with it the Lossless Scaling list the owner chose is done apart from HDR (skipped: the owner's e-ink displays cannot show it) and what is impossible (LS1 and LSFG, proprietary). The open follow-ups, carried over: the live runs and owner steps of plans 16 (57), 18 (58), 19 (59), 20 (60), 21 (61), 22 (62) and 23 (63); the access key of Preferred GPU if the owner wants G (decision 2); a picture rule that tells the card's "No Signal" screen from a console picture and ending a live check when its window is closed; a shared fence for Direct3D 11 to 12 and FRC on a native Direct3D 12 device; a fullscreen that presents straight to the screen; the plan 8 follow-ups list as it stands.
- [ ] **Step 3: Full `.\build.bat`**, figures into HANDOFF. **Commit**: "Plan 23 task 5: the live check's GPU, and HANDOFF".

---

## Self-review against the spec

- **What the owner gets:** the submenu, its place after Renderer, its entries, object names, ticks (Automatic for a missing name) and status tip (Task 4 Step 2; the key P is decision 2, flagged to the owner); the question with its title, texts and buttons, Yes saving, starting with the same command line and quitting, No's message (Task 4 Step 3, decisions 7 and 8); the field naming the adapter (Task 4 Step 4, decision 10); `[video] gpu`, `#2`, unknown values kept (Task 1); the missing notice once per start as a pop-up, the setting kept (Tasks 2 to 4, decision 9); the failed start retried in the same run before any window, with its notice (Task 2, decision 5), the renderers' Direct3D 11 fallback unchanged on the chosen adapter (the presenter's `init` is unchanged apart from the index).
- **How it works:** `core/gpu_choice` with `AdapterRow`, `AdapterNames`, `FindAdapter` and the texts (Task 1); `engine/adapters` with `EnumAdapters1` and the software flag left out, rows and DXGI indexes (Task 2); the index decided once and given to `ovi.adapter` and the output stage's three devices (Tasks 2 and 3, decision 3); the frame tap, presenters, generator and AMF FRC following their devices, the preview on the same adapter (Task 3 Step 3); the status bar's name from the engine (decision 6: the DXGI row, matched by the device's LUID, as `gs_get_adapter_name` does not exist).
- **Checks:** unit (Task 1); engine check on each adapter, name and frames (Task 2); self-test's short run on the second adapter with the presenters' basic lines and one generator bench case (Task 3); ui check: the submenu, choosing, the question answered No and its message, the missing notice through the check-only path (Task 4, decision 11); live `--gpu` and `-Gpu` with the adapter in the report (Task 5); owner step 63 (Task 5 Step 2).
- **Not in this plan:** separate adapters, a change without a restart (Known limits).
- **Names:** `preferredGpu`, `gpuAutomatic`, `gpu<n>`, `rendererField`, `Settings::gpu`, `DxgiAdapter::written_name`, `GpuDecision::notice`, `kFirstAdapter`, `StartEngineOnGpu`, `noteGpuNotice`, `applyPreferredGpu`, `requestRestart`, `restartRequested`, `setGpuAnswerForCheck`, `gpuQuestionsForCheck`, `restartRequestsForCheck`, `CheckPreferredGpu`, `CheckGpuRestored`, `CheckOtherAdapter`, `CheckGeneratorBenchOn` are used the same way in every task.
