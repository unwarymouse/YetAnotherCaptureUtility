# Recording Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** File > Start Recording and File > Recording Settings...: OBS's own encoders (x264, AMD, NVENC, QSV) with OBS's Simple mode presets and an Advanced mode that shows the encoder's own OBS settings. A recording writes libobs's canvas (the capture with its filters and deinterlacing, at the source's size and frame rate) to MKV, MP4, Hybrid MP4 or Lossless AVI, with the capture's sound, without changing the live view.

**Architecture:**
- **Pure layer:** `core/record_presets.{h,cpp}` holds the presets and every text. It has the Simple mode mapping ported from OBS's `SimpleOutput.cpp`, the frame-rate snap, the canvas rate and divisor, and the file extension and output id.
- **Engine:**
  - It loads OBS's encoder and output plugins.
  - It owns a `Recorder` (`engine/recorder.{h,cpp}`: the encoders and the output) and a sound forwarder (`engine/record_audio.{h,cpp}`). The forwarder is an internal audio source fed by an audio capture callback on the sound's source, so the recording's sound has the owner's own sync offset and full level.
  - While recording, it resets libobs's canvas to the recording canvas: the source's rate × k, NV12, Rec. 709, partial range. It puts the live-view canvas back afterwards.
  - Every engine call that would reset the canvas or change the source stops the recording first and keeps the reason for the window (`takeRecordingEnd`).
- **Window:** it gets the menu entries, the key, the `REC` field, the one-time notice, the status messages and the Recording Settings dialog. The dialog reuses OBS's properties view with the filter panel's keyboard fixes, moved into a shared file.

**Tech Stack:** C++20, MSVC, libobs 33.0.1 (obs-x264, obs-ffmpeg, obs-nvenc, obs-qsv11, obs-outputs), Qt 6, OBS's `properties-view`, `tests/check.h`, a new `record` ctest entry (FFmpeg's `ffprobe.exe` from the OBS dependency pack reads the files), the self-test, the ui check, and the live check.

**Spec:** `docs/superpowers/specs/2026-12-05-recording-design.md`. It is binding and was approved by the owner on 2026-12-05. The decisions this plan adds:

1. **Access keys.** The File menu already uses S (Capture Source), T (Settings), P (Profile) and X (Exit). So the entries are `Start &Recording` / `Stop &Recording` and `Recordin&g Settings...`. The spec has been updated to say so.
2. **`[record] quality` values** are `high|indistinguishable|lossless|advanced`, not the spec's `hq`. OBS's own ini calls Indistinguishable "HQ", so `hq` for High Quality would mislead anyone who reads both. The spec has been updated to say so.
3. **The notice** ends with ` This message is shown once.`, like every other one-time notice of the program.
4. **The engine owns the stop rule.**
   - `setCapture`, `setTestPattern`, `clearCapture`, a `setCanvasSize` that would change the size, and `stop` each call `stopRecordingFor(reason)` first when a recording runs. That finishes the file and queues a `RecordEnd{path, reason, failed=false}`.
   - libobs's own stop with an error code queues `RecordEnd{path, reason, failed=true}`. It is set by the output's `stop` signal on libobs's thread and taken, and cleaned up, on the owner thread in `takeRecordingEnd`.
   - The window calls `takeRecordingEnd` at every poll. A `failed` end shows a box too.
   - The window's own Stop and its Exit call `stopRecording()` (no `RecordEnd`) and show `Recording saved: <file name>`.
5. **The source's rate** (`MainWindow::recordSourceRate()`):
   - Card, or the test pattern: `SnapFrameRate(1e9 / stage_->captureIntervalNs())` when the interval is non-zero, else `FrameRateFromInterval(settings_.frame_interval)`.
   - Window, display and game capture: 60/1.
6. **The sound forwarder.**
   - It is a private source of the program's own type `yavcu_record_audio`, registered with `OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED`, so the filter windows and OBS's lists leave it out.
   - It is made with `obs_source_create_private`, has mixers 1, volume 1 and no monitoring, and sits in output channel 2 while recording.
   - An `obs_source_add_audio_capture_callback` on the engine's sound source sends each packet on with `obs_source_output_audio`: 48 kHz, stereo, float planar, and the packet's timestamp plus the offset. A packet whose timestamp would go below 0 is dropped.
   - `replaceSound` moves the callback to the new sound source.
   - The test pattern without sound has no carrier with audio, so the recording has an audio track of silence. libobs still mixes channel 2. This is accepted; the record check judges that an audio stream exists.
7. **Lossless** uses `ffmpeg_output` with `url`, `format_name` avi, `video_encoder` utvideo, `audio_encoder` pcm_s16le, `obs_output_set_media(output, obs_get_video(), obs_get_audio())` and `obs_output_set_mixers(output, 1)`, on a canvas at the source's own rate (k 1, spec).
8. **Plugins load at start-up.** Task 2 measures it. If the five plugins add more than 300 ms to `Engine::start` (median of 5 starts each way, printed by the record check), the controller stops and asks the owner before Task 3 instead of adding lazy loading on its own.
9. **The checks never record into the owner's folders.** Every check passes its own temporary folder. The ui check's window uses the check's settings path, so `[record] folder` is the check's own.
10. **The live check's `--record <encoder ini value>`** records for the measuring period into `%TEMP%\yavcu-live-record` and prints `record: <file> <frames> frames <bytes> bytes, encoder <id>`. It judges that the file has frames = rate × seconds within 5 %, and that the `pace:` lines are judged as usual. The file is deleted after ffprobe has read it.

## Global Constraints

- **Branch:** `plan-27-recording`, which already exists with the spec. Never commit to or switch to `master`.
- **Code style:**
  - Windows 10, MSVC, no warnings (`/W4`), LF line endings.
  - SPDX header (`GPL-2.0-or-later`) on new files; comments in full sentences.
  - Nothing under `obs-studio/` is touched.
  - Code ported from OBS says so in a comment naming `frontend/utility/SimpleOutput.cpp`, OBS 33.0.1.
- **What implementers never do:**
  - Run the live or first-run check, `run.bat` or the normal viewer.
  - Touch the user's settings (`yavcu.ini` beside the program), filters, markers or shader caches.
  - Record into the user's Videos folder. Every check records into a temporary folder it removes.
- **Checks stay silent and in the background:** no check plays sound (`SilenceChecks`; `YAVCU_CHECK_SOUND=1` for real sound) or takes the focus.
- **Exact texts** (spec plus decisions 1 to 3):
  - File menu entries:
    - `Start &Recording` / `Stop &Recording` (object name `record`)
    - `Recordin&g Settings...` (`recordSettings`), after `Capture &Source...` and before `Se&ttings...`
  - Status field and messages:
    - the field `REC h:mm:ss` (object name `recordField`)
    - `Recording saved: <file name>`
    - `Recording stopped: <reason>`
    - the reasons `the capture source changed`, `the picture size changed`, `the program is restarting`, `the program is closing`
    - `The encoder <name> is not available; Software (x264) is used.`
  - Boxes, all titled `Recording`:
    - the notice: `Recordings hold the capture with its filters, at its own size and frame rate. Frame generation and scaling are not recorded. This message is shown once.`
    - the folder refusal: `The folder <folder> cannot be written to. Choose another in File > Recording Settings....`
  - The dialog:
    - title `Recording Settings - Yet Another Video Capture Utility`
    - labels `&Folder:`, `&Browse...`, `F&ormat:`, `&Encoder:`, `&Quality:`, `&Defaults`
    - the Lossless note `Lossless recordings are AVI files (UT Video and PCM sound), as OBS makes them.`
  - The encoder, format and quality texts in `record_presets.cpp`.
  - Settings:
    - `[record] folder`, `format`, `encoder`, `quality`, `advanced_<encoder>`
    - `[view] record_notice_shown`
    - `[keys] record` (default `Ctrl+R`)
- **No weaker checks:** do not weaken or remove a check. Lists of expected entries that grow by the new entries (the File menu's, the key list's) are updates.
- **Known flaky lines,** as in plans 16 to 26 (rerun once, report both runs):
  - `engine`: its sound lines.
  - `selftest`, `selftest-d3d12`, `selftest-d3d10` and `ui`:
    - generator shaders ready within 10 s
    - generator timing
    - the catch-up's median lag
    - the frame tap's skipped line
    - keyboard focus and title bar lines
    - the menu keyboard focus
    - the x3/x4 "rate shown" lines
    - "at least 30 frames are presented in the 1.5 seconds after a rebuild"
    - the engine's upstream-gap line
    - selftest-d3d10's Adaptive uneven-repeat lines
- **Time limits:**
  - The ui check runs close to its 360 s. Its new section may add at most 20 s and prints its own duration.
  - The self-test's new section may add at most 15 s.
  - The new `record` entry has a 120 s limit.
- **Commit trailer:** `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- **Commands:**
  - `.\build.bat`: configure, build, and every entry.
  - Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
  - One entry: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure`. The entries are `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`, and the new `record`.

---

### Task 1: The presets, the texts and the settings

**Files:**
- Create: `src/core/record_presets.h`, `src/core/record_presets.cpp`, `tests/test_record_presets.cpp`.
- Modify:
  - `src/CMakeLists.txt`: the core list, after `core/picture_click.h core/picture_click.cpp`, or the last core pair if that is not there.
  - `tests/CMakeLists.txt`: the unit test list.
  - `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`.

**Produces:**
- The enums `RecordFormat`, `RecordEncoder` and `RecordQuality`, and the structs `FrameRate`, `RecordCanvas` and `EncoderValue`.
- The functions listed in the header below.
- The `Settings` fields `record_folder`, `record_format`, `record_encoder`, `record_quality`, `record_advanced`, `record_notice_shown` and `key_record`.

- [ ] **Step 1: The failing unit tests.** `tests/test_record_presets.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/record_presets.h"

using namespace yavcu;

namespace {
const EncoderValue *Find(const std::vector<EncoderValue> &values, const char *key)
{
	for (const EncoderValue &v : values)
		if (v.key == key)
			return &v;
	return nullptr;
}
bool Text(const std::vector<EncoderValue> &values, const char *key, const char *text)
{
	const EncoderValue *v = Find(values, key);
	return v && v->kind == EncoderValue::Kind::Text && v->text == text;
}
bool Number(const std::vector<EncoderValue> &values, const char *key, int64_t number)
{
	const EncoderValue *v = Find(values, key);
	return v && v->kind == EncoderValue::Kind::Number && v->number == number;
}
bool Flag(const std::vector<EncoderValue> &values, const char *key, bool flag)
{
	const EncoderValue *v = Find(values, key);
	return v && v->kind == EncoderValue::Kind::Flag && v->flag == flag;
}
} // namespace

TEST(record_encoder_rows_in_the_dialogs_order)
{
	const std::vector<RecordEncoder> &all = AllRecordEncoders();
	CHECK_EQ((int)all.size(), 10);
	const char *ini[] = {"x264", "x264_lowcpu", "amd", "amd_hevc", "amd_av1", "nvenc", "nvenc_hevc", "nvenc_av1", "qsv", "qsv_av1"};
	const char *ids[] = {"obs_x264",           "obs_x264",          "h264_texture_amf",   "h265_texture_amf", "av1_texture_amf",
			     "obs_nvenc_h264_tex", "obs_nvenc_hevc_tex", "obs_nvenc_av1_tex", "obs_qsv11_v2",     "obs_qsv11_av1"};
	for (size_t i = 0; i < all.size(); i++) {
		CHECK(std::string(RecordEncoderIniValue(all[i])) == ini[i]);
		CHECK(std::string(RecordEncoderId(all[i])) == ids[i]);
		RecordEncoder parsed = RecordEncoder::Qsv;
		CHECK(ParseRecordEncoder(ini[i], &parsed) && parsed == all[i]);
	}
	CHECK(std::string(RecordEncoderText(RecordEncoder::X264)) == "Software (x264)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::X264LowCpu)) ==
	      "Software (x264 low CPU usage preset, increases file size)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::Amd)) == "Hardware (AMD, H.264)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::AmdHevc)) == "Hardware (AMD, HEVC)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::AmdAv1)) == "Hardware (AMD, AV1)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::Nvenc)) == "Hardware (NVENC, H.264)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::NvencHevc)) == "Hardware (NVENC, HEVC)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::NvencAv1)) == "Hardware (NVENC, AV1)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::Qsv)) == "Hardware (QSV, H.264)");
	CHECK(std::string(RecordEncoderText(RecordEncoder::QsvAv1)) == "Hardware (QSV, AV1)");
	RecordEncoder e = RecordEncoder::Amd;
	CHECK(ParseRecordEncoder("X264", &e) && e == RecordEncoder::X264); // without case
	CHECK(!ParseRecordEncoder("jim_nvenc", &e));
	CHECK(!ParseRecordEncoder("", &e));
}

TEST(record_formats_and_qualities)
{
	RecordFormat f = RecordFormat::Mp4;
	CHECK(ParseRecordFormat("mkv", &f) && f == RecordFormat::Mkv);
	CHECK(ParseRecordFormat("mp4", &f) && f == RecordFormat::Mp4);
	CHECK(ParseRecordFormat("hybrid_mp4", &f) && f == RecordFormat::HybridMp4);
	CHECK(!ParseRecordFormat("flv", &f));
	CHECK(std::string(RecordFormatIniValue(RecordFormat::HybridMp4)) == "hybrid_mp4");
	CHECK(std::string(RecordFormatText(RecordFormat::Mkv)) == "MKV (.mkv)");
	CHECK(std::string(RecordFormatText(RecordFormat::Mp4)) == "MP4 (.mp4)");
	CHECK(std::string(RecordFormatText(RecordFormat::HybridMp4)) == "Hybrid MP4 (.mp4)");
	CHECK_EQ((int)AllRecordFormats().size(), 3);
	RecordQuality q = RecordQuality::Advanced;
	CHECK(ParseRecordQuality("high", &q) && q == RecordQuality::High);
	CHECK(ParseRecordQuality("indistinguishable", &q) && q == RecordQuality::Indistinguishable);
	CHECK(ParseRecordQuality("lossless", &q) && q == RecordQuality::Lossless);
	CHECK(ParseRecordQuality("advanced", &q) && q == RecordQuality::Advanced);
	CHECK(!ParseRecordQuality("hq", &q)); // decision 2
	CHECK(std::string(RecordQualityText(RecordQuality::High)) == "High Quality, Medium File Size");
	CHECK(std::string(RecordQualityText(RecordQuality::Indistinguishable)) == "Indistinguishable Quality, Large File Size");
	CHECK(std::string(RecordQualityText(RecordQuality::Lossless)) == "Lossless Quality, Tremendously Large File Size");
	CHECK(std::string(RecordQualityText(RecordQuality::Advanced)) == "Advanced");
	CHECK_EQ((int)AllRecordQualities().size(), 4);
}

TEST(record_crf_follows_obs_calc_crf)
{
	CHECK_EQ(RecordCrf(RecordEncoder::X264, RecordQuality::High, 1920, 1080), 23);
	CHECK_EQ(RecordCrf(RecordEncoder::X264, RecordQuality::Indistinguishable, 1920, 1080), 16);
	CHECK_EQ(RecordCrf(RecordEncoder::X264LowCpu, RecordQuality::High, 1920, 1080), 21);
	CHECK_EQ(RecordCrf(RecordEncoder::Amd, RecordQuality::High, 1280, 720), 21);           // 10 * (1 - 1468.6 / 2000) = 2.66
	CHECK_EQ(RecordCrf(RecordEncoder::Nvenc, RecordQuality::Indistinguishable, 640, 360), 10); // 6.33 off
	CHECK_EQ(RecordCrf(RecordEncoder::Qsv, RecordQuality::High, 3840, 2160), 23);          // no reduction above 2000
}

TEST(record_simple_encoder_values)
{
	const std::vector<EncoderValue> x264 = SimpleEncoderValues(RecordEncoder::X264, 23, false);
	CHECK(Text(x264, "rate_control", "CRF") && Number(x264, "crf", 23) && Flag(x264, "use_bufsize", true) &&
	      Text(x264, "profile", "high") && Text(x264, "preset", "veryfast"));
	CHECK(Text(SimpleEncoderValues(RecordEncoder::X264LowCpu, 21, false), "preset", "ultrafast"));
	for (RecordEncoder amd : {RecordEncoder::Amd, RecordEncoder::AmdHevc, RecordEncoder::AmdAv1}) {
		const std::vector<EncoderValue> v = SimpleEncoderValues(amd, 16, false);
		CHECK(Text(v, "rate_control", "CQP") && Number(v, "cqp", 16) && Text(v, "profile", "high") &&
		      Text(v, "preset", "quality"));
	}
	const std::vector<EncoderValue> nv = SimpleEncoderValues(RecordEncoder::Nvenc, 23, false);
	CHECK(Text(nv, "rate_control", "CQP") && Number(nv, "cqp", 23) && Text(nv, "profile", "high"));
	CHECK(Text(SimpleEncoderValues(RecordEncoder::NvencHevc, 23, false), "profile", "main"));
	CHECK(Text(SimpleEncoderValues(RecordEncoder::NvencAv1, 23, false), "profile", "main"));
	const std::vector<EncoderValue> icq = SimpleEncoderValues(RecordEncoder::Qsv, 23, true);
	CHECK(Text(icq, "rate_control", "ICQ") && Number(icq, "icq_quality", 23) && Text(icq, "profile", "high") &&
	      !Find(icq, "cqp"));
	const std::vector<EncoderValue> cqp = SimpleEncoderValues(RecordEncoder::Qsv, 23, false);
	CHECK(Text(cqp, "rate_control", "CQP") && Number(cqp, "cqp", 23) && !Find(cqp, "icq_quality"));
	const std::vector<EncoderValue> av1 = SimpleEncoderValues(RecordEncoder::QsvAv1, 23, true); // AV1: CQP always
	CHECK(Text(av1, "rate_control", "CQP") && Number(av1, "cqp", 23));
}

TEST(record_frame_rate_snap)
{
	CHECK(SnapFrameRate(60.0) == (FrameRate{60, 1}));
	CHECK(SnapFrameRate(59.95) == (FrameRate{60000, 1001}));
	CHECK(SnapFrameRate(59.9402) == (FrameRate{60000, 1001}));
	CHECK(SnapFrameRate(29.97) == (FrameRate{30000, 1001}));
	CHECK(SnapFrameRate(30.02) == (FrameRate{30, 1}));
	CHECK(SnapFrameRate(23.976) == (FrameRate{24000, 1001}));
	CHECK(SnapFrameRate(119.9) == (FrameRate{120000, 1001}));
	CHECK(SnapFrameRate(143.9) == (FrameRate{144, 1}));
	CHECK(SnapFrameRate(37.4) == (FrameRate{37, 1})); // not a common rate: rounded
	CHECK(SnapFrameRate(0.0) == (FrameRate{60, 1}));
	CHECK(SnapFrameRate(-5.0) == (FrameRate{60, 1}));
	CHECK(SnapFrameRate(5000.0) == (FrameRate{1000, 1}));
	CHECK(FrameRateFromInterval(166833) == (FrameRate{60000, 1001}));
	CHECK(FrameRateFromInterval(333333) == (FrameRate{30, 1}));
	CHECK(FrameRateFromInterval(333667) == (FrameRate{30000, 1001}));
	CHECK(FrameRateFromInterval(0) == (FrameRate{60, 1}));
}

TEST(record_canvas_rate_and_divisor)
{
	auto canvas = [](FrameRate source, bool lossless) { return RecordCanvasFor(source, lossless); };
	CHECK(canvas({60, 1}, false).rate == (FrameRate{120, 1}) && canvas({60, 1}, false).divisor == 2);
	CHECK(canvas({60000, 1001}, false).rate == (FrameRate{120000, 1001}) && canvas({60000, 1001}, false).divisor == 2);
	CHECK(canvas({30, 1}, false).rate == (FrameRate{120, 1}) && canvas({30, 1}, false).divisor == 4);
	CHECK(canvas({50, 1}, false).rate == (FrameRate{100, 1}) && canvas({50, 1}, false).divisor == 2);
	CHECK(canvas({24, 1}, false).rate == (FrameRate{120, 1}) && canvas({24, 1}, false).divisor == 5);
	CHECK(canvas({24000, 1001}, false).rate == (FrameRate{120000, 1001}) && canvas({24000, 1001}, false).divisor == 5);
	CHECK(canvas({144, 1}, false).rate == (FrameRate{144, 1}) && canvas({144, 1}, false).divisor == 1);
	CHECK(canvas({0, 1}, false).rate == (FrameRate{120, 1}) && canvas({0, 1}, false).divisor == 2); // unknown: 60
	CHECK(canvas({60, 1}, true).rate == (FrameRate{60, 1}) && canvas({60, 1}, true).divisor == 1);  // decision 7
}

TEST(record_extensions_and_outputs)
{
	CHECK(std::string(RecordExtension(RecordFormat::Mkv, RecordQuality::High)) == "mkv");
	CHECK(std::string(RecordExtension(RecordFormat::Mp4, RecordQuality::Advanced)) == "mp4");
	CHECK(std::string(RecordExtension(RecordFormat::HybridMp4, RecordQuality::Indistinguishable)) == "mp4");
	CHECK(std::string(RecordExtension(RecordFormat::Mp4, RecordQuality::Lossless)) == "avi");
	CHECK(std::string(RecordOutputId(RecordFormat::Mkv, RecordQuality::High)) == "ffmpeg_muxer");
	CHECK(std::string(RecordOutputId(RecordFormat::Mp4, RecordQuality::High)) == "ffmpeg_muxer");
	CHECK(std::string(RecordOutputId(RecordFormat::HybridMp4, RecordQuality::High)) == "mp4_output");
	CHECK(std::string(RecordOutputId(RecordFormat::HybridMp4, RecordQuality::Lossless)) == "ffmpeg_output");
}

TEST(record_texts)
{
	CHECK(std::string(RecordStartText()) == "Start &Recording");
	CHECK(std::string(RecordStopText()) == "Stop &Recording");
	CHECK(std::string(RecordSettingsMenuText()) == "Recordin&g Settings...");
	CHECK(std::string(RecordSettingsTitle()) == "Recording Settings - Yet Another Video Capture Utility");
	CHECK(std::string(RecordBoxTitle()) == "Recording");
	CHECK(std::string(RecordNoticeText()) ==
	      "Recordings hold the capture with its filters, at its own size and frame rate. Frame generation and scaling are not "
	      "recorded. This message is shown once.");
	CHECK(RecordFieldText(0) == "REC 0:00:00");
	CHECK(RecordFieldText(83) == "REC 0:01:23");
	CHECK(RecordFieldText(36000 + 59) == "REC 10:00:59");
	CHECK(RecordFieldText(-4) == "REC 0:00:00");
	CHECK(RecordSavedMessage("2026-12-05 21-04-11.mkv") == "Recording saved: 2026-12-05 21-04-11.mkv");
	CHECK(RecordStoppedMessage("the picture size changed") == "Recording stopped: the picture size changed");
	CHECK(RecordFallbackMessage(RecordEncoder::NvencAv1) ==
	      "The encoder Hardware (NVENC, AV1) is not available; Software (x264) is used.");
	CHECK(RecordFolderError("D:\\Clips") ==
	      "The folder D:\\Clips cannot be written to. Choose another in File > Recording Settings....");
	CHECK(std::string(RecordLosslessNote()) ==
	      "Lossless recordings are AVI files (UT Video and PCM sound), as OBS makes them.");
	CHECK(std::string(kRecordReasonSource) == "the capture source changed");
	CHECK(std::string(kRecordReasonSize) == "the picture size changed");
	CHECK(std::string(kRecordReasonRestart) == "the program is restarting");
	CHECK(std::string(kRecordReasonClosing) == "the program is closing");
	CHECK(std::string(kDefaultKeyRecord) == "Ctrl+R");
}
```

  In `tests/test_settings.cpp`, two tests in the file's style:
  - `settings_record_defaults_and_round_trip`:
    - Defaults: `record_folder` is empty, the format is `Mkv`, the encoder `X264`, the quality `High`, `record_advanced` is empty, `record_notice_shown` is false, and `key_record == "Ctrl+R"`.
    - A file saved with folder `D:\Clips`, format `HybridMp4`, encoder `Amd`, quality `Advanced`, `record_advanced["amd"] = "{\"cqp\": 18, \"preset\": \"quality\"}"`, `record_notice_shown = true` and `key_record = "Ctrl+Shift+R"`:
      - contains `"[record]\n"`
      - contains `"advanced_amd={\"cqp\": 18, \"preset\": \"quality\"}\n"`
      - contains `"record_notice_shown=true\n"` after `"[view]\n"`
      - contains `"record=Ctrl+Shift+R\n"` after `"[keys]\n"`
      - reads back equal, with no warnings.
    - `"[record]\nformat=flv\nencoder=jim\nquality=hq\n"` reads the defaults, with three warnings.
  - `settings_header_comment_names_the_record_keys`: a saved default file has a line starting `; [record] folder:`.

  Run a build only. It fails because there is no header yet.

- [ ] **Step 2: The header.** `src/core/record_presets.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// File > Start Recording and File > Recording Settings... (plan 27): OBS's Simple output mode as the program offers it, the
// recording canvas's rate, and every text of the recording. The Simple mode mapping is ported from OBS Studio 33.0.1's
// frontend/utility/SimpleOutput.cpp (GPL-2.0-or-later).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

enum class RecordFormat { Mkv, Mp4, HybridMp4 };
enum class RecordEncoder { X264, X264LowCpu, Amd, AmdHevc, AmdAv1, Nvenc, NvencHevc, NvencAv1, Qsv, QsvAv1 };
enum class RecordQuality { High, Indistinguishable, Lossless, Advanced };

// The ini values (lower case; parsing ignores case), the dialog's texts, and the lists in the dialog's order.
const char *RecordFormatIniValue(RecordFormat format); // mkv, mp4, hybrid_mp4
bool ParseRecordFormat(const std::string &text, RecordFormat *out);
const char *RecordFormatText(RecordFormat format); // "MKV (.mkv)", "MP4 (.mp4)", "Hybrid MP4 (.mp4)"
const std::vector<RecordFormat> &AllRecordFormats();
const char *RecordEncoderIniValue(RecordEncoder encoder); // OBS's Simple mode values: x264, x264_lowcpu, amd, ...
bool ParseRecordEncoder(const std::string &text, RecordEncoder *out);
const char *RecordEncoderText(RecordEncoder encoder); // OBS's Simple mode names, as "Hardware (AMD, H.264)"
const char *RecordEncoderId(RecordEncoder encoder);   // libobs's encoder id, as "h264_texture_amf"
const std::vector<RecordEncoder> &AllRecordEncoders();
const char *RecordQualityIniValue(RecordQuality quality); // high, indistinguishable, lossless, advanced
bool ParseRecordQuality(const std::string &text, RecordQuality *out);
const char *RecordQualityText(RecordQuality quality);
const std::vector<RecordQuality> &AllRecordQualities();

// OBS's CalcCRF: 16 for Indistinguishable, else 23; 2 less for x264's low CPU preset; up to 10 less for a canvas whose diagonal
// is under 2000 pixels. The quantizer of every encoder's Simple mode (x264's CRF, the others' CQP or ICQ).
int RecordCrf(RecordEncoder encoder, RecordQuality quality, uint32_t width, uint32_t height);

// One setting of an encoder's obs_data.
struct EncoderValue {
	enum class Kind { Text, Number, Flag };
	std::string key;
	Kind kind = Kind::Text;
	std::string text;
	int64_t number = 0;
	bool flag = false;
};
// OBS's UpdateRecordingSettings_* for the encoder, with the quantizer `crf` (RecordCrf). qsv_icq: QSV's H.264 encoder lists ICQ
// among its rate controls (OBS's icq_available); its AV1 encoder always takes CQP.
std::vector<EncoderValue> SimpleEncoderValues(RecordEncoder encoder, int crf, bool qsv_icq);

struct FrameRate {
	uint32_t num = 0;
	uint32_t den = 1;
	bool operator==(const FrameRate &) const = default;
};
// The nearest of 23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60, 72, 75, 90, 100, 119.88, 120, 144, 165 and 240 within 0.2 %;
// else the rate rounded to a whole number, 1 to 1000. 60 for a rate of 0 or less.
FrameRate SnapFrameRate(double fps);
// A capture device's frame interval in 100 ns units, snapped; 60 for 0 or less.
FrameRate FrameRateFromInterval(int64_t interval_100ns);

// libobs's canvas while recording: the source's rate times the divisor, the smallest whole number that makes it at least 100
// fps; the encoder takes every divisor-th frame. A source rate of 0 counts as 60. Lossless (OBS's ffmpeg_output, which has no
// divisor): the source's rate, divisor 1.
struct RecordCanvas {
	FrameRate rate;
	uint32_t divisor = 1;
};
RecordCanvas RecordCanvasFor(FrameRate source, bool lossless);

const char *RecordExtension(RecordFormat format, RecordQuality quality); // mkv, mp4, or avi for Lossless
const char *RecordOutputId(RecordFormat format, RecordQuality quality);  // ffmpeg_muxer, mp4_output, ffmpeg_output (Lossless)

inline constexpr const char *kRecordAudioEncoderId = "ffmpeg_aac";
inline constexpr int kRecordAudioBitrate = 192;                           // OBS 33's Simple mode recording (SimpleOutput.cpp), kb/s
inline constexpr const char *kRecordFileNameFormat = "%CCYY-%MM-%DD %hh-%mm-%ss"; // OBS's default
inline constexpr const char *kDefaultKeyRecord = "Ctrl+R";
inline constexpr const char *kRecordReasonSource = "the capture source changed";
inline constexpr const char *kRecordReasonSize = "the picture size changed";
inline constexpr const char *kRecordReasonRestart = "the program is restarting";
inline constexpr const char *kRecordReasonClosing = "the program is closing";

const char *RecordStartText();        // "Start &Recording"
const char *RecordStopText();         // "Stop &Recording"
const char *RecordSettingsMenuText(); // "Recordin&g Settings..."
const char *RecordSettingsTitle();    // "Recording Settings - Yet Another Video Capture Utility"
const char *RecordBoxTitle();         // "Recording"
const char *RecordNoticeText();       // ends with "This message is shown once."
const char *RecordLosslessNote();
std::string RecordFieldText(int64_t seconds); // "REC h:mm:ss"
std::string RecordSavedMessage(const std::string &file_name);
std::string RecordStoppedMessage(const std::string &reason);
std::string RecordFallbackMessage(RecordEncoder missing);
std::string RecordFolderError(const std::string &folder);

} // namespace yavcu
```

- [ ] **Step 3: The source.** `src/core/record_presets.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The Simple mode mapping below (the encoder ids, CalcCRF and the UpdateRecordingSettings_* values) is ported from OBS Studio
// 33.0.1's frontend/utility/SimpleOutput.cpp (GPL-2.0-or-later).
#include "core/record_presets.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace yavcu {
namespace {

std::string Lower(std::string text)
{
	for (char &c : text)
		c = (char)std::tolower((unsigned char)c);
	return text;
}

struct EncoderRow {
	RecordEncoder encoder;
	const char *ini;
	const char *text;
	const char *id;
};
const EncoderRow kEncoders[] = {
	{RecordEncoder::X264, "x264", "Software (x264)", "obs_x264"},
	{RecordEncoder::X264LowCpu, "x264_lowcpu", "Software (x264 low CPU usage preset, increases file size)", "obs_x264"},
	{RecordEncoder::Amd, "amd", "Hardware (AMD, H.264)", "h264_texture_amf"},
	{RecordEncoder::AmdHevc, "amd_hevc", "Hardware (AMD, HEVC)", "h265_texture_amf"},
	{RecordEncoder::AmdAv1, "amd_av1", "Hardware (AMD, AV1)", "av1_texture_amf"},
	{RecordEncoder::Nvenc, "nvenc", "Hardware (NVENC, H.264)", "obs_nvenc_h264_tex"},
	{RecordEncoder::NvencHevc, "nvenc_hevc", "Hardware (NVENC, HEVC)", "obs_nvenc_hevc_tex"},
	{RecordEncoder::NvencAv1, "nvenc_av1", "Hardware (NVENC, AV1)", "obs_nvenc_av1_tex"},
	{RecordEncoder::Qsv, "qsv", "Hardware (QSV, H.264)", "obs_qsv11_v2"},
	{RecordEncoder::QsvAv1, "qsv_av1", "Hardware (QSV, AV1)", "obs_qsv11_av1"},
};
const EncoderRow &Row(RecordEncoder encoder)
{
	for (const EncoderRow &row : kEncoders)
		if (row.encoder == encoder)
			return row;
	return kEncoders[0];
}

struct FormatRow {
	RecordFormat format;
	const char *ini;
	const char *text;
};
const FormatRow kFormats[] = {{RecordFormat::Mkv, "mkv", "MKV (.mkv)"},
			      {RecordFormat::Mp4, "mp4", "MP4 (.mp4)"},
			      {RecordFormat::HybridMp4, "hybrid_mp4", "Hybrid MP4 (.mp4)"}};

struct QualityRow {
	RecordQuality quality;
	const char *ini;
	const char *text;
};
const QualityRow kQualities[] = {
	{RecordQuality::High, "high", "High Quality, Medium File Size"},
	{RecordQuality::Indistinguishable, "indistinguishable", "Indistinguishable Quality, Large File Size"},
	{RecordQuality::Lossless, "lossless", "Lossless Quality, Tremendously Large File Size"},
	{RecordQuality::Advanced, "advanced", "Advanced"}};

EncoderValue TextValue(const char *key, const char *text)
{
	EncoderValue v;
	v.key = key;
	v.kind = EncoderValue::Kind::Text;
	v.text = text;
	return v;
}
EncoderValue NumberValue(const char *key, int64_t number)
{
	EncoderValue v;
	v.key = key;
	v.kind = EncoderValue::Kind::Number;
	v.number = number;
	return v;
}
EncoderValue FlagValue(const char *key, bool flag)
{
	EncoderValue v;
	v.key = key;
	v.kind = EncoderValue::Kind::Flag;
	v.flag = flag;
	return v;
}

const FrameRate kCommonRates[] = {{24000, 1001}, {24, 1},  {25, 1},  {30000, 1001}, {30, 1},  {48, 1},
				  {50, 1},       {60000, 1001}, {60, 1}, {72, 1},  {75, 1},  {90, 1},
				  {100, 1},      {120000, 1001}, {120, 1}, {144, 1}, {165, 1}, {240, 1}};

} // namespace

const char *RecordFormatIniValue(RecordFormat format)
{
	for (const FormatRow &row : kFormats)
		if (row.format == format)
			return row.ini;
	return kFormats[0].ini;
}

bool ParseRecordFormat(const std::string &text, RecordFormat *out)
{
	const std::string lower = Lower(text);
	for (const FormatRow &row : kFormats)
		if (lower == row.ini) {
			*out = row.format;
			return true;
		}
	return false;
}

const char *RecordFormatText(RecordFormat format)
{
	for (const FormatRow &row : kFormats)
		if (row.format == format)
			return row.text;
	return kFormats[0].text;
}

const std::vector<RecordFormat> &AllRecordFormats()
{
	static const std::vector<RecordFormat> all = {RecordFormat::Mkv, RecordFormat::Mp4, RecordFormat::HybridMp4};
	return all;
}

const char *RecordEncoderIniValue(RecordEncoder encoder)
{
	return Row(encoder).ini;
}

bool ParseRecordEncoder(const std::string &text, RecordEncoder *out)
{
	const std::string lower = Lower(text);
	for (const EncoderRow &row : kEncoders)
		if (lower == row.ini) {
			*out = row.encoder;
			return true;
		}
	return false;
}

const char *RecordEncoderText(RecordEncoder encoder)
{
	return Row(encoder).text;
}

const char *RecordEncoderId(RecordEncoder encoder)
{
	return Row(encoder).id;
}

const std::vector<RecordEncoder> &AllRecordEncoders()
{
	static const std::vector<RecordEncoder> all = [] {
		std::vector<RecordEncoder> out;
		for (const EncoderRow &row : kEncoders)
			out.push_back(row.encoder);
		return out;
	}();
	return all;
}

const char *RecordQualityIniValue(RecordQuality quality)
{
	for (const QualityRow &row : kQualities)
		if (row.quality == quality)
			return row.ini;
	return kQualities[0].ini;
}

bool ParseRecordQuality(const std::string &text, RecordQuality *out)
{
	const std::string lower = Lower(text);
	for (const QualityRow &row : kQualities)
		if (lower == row.ini) {
			*out = row.quality;
			return true;
		}
	return false;
}

const char *RecordQualityText(RecordQuality quality)
{
	for (const QualityRow &row : kQualities)
		if (row.quality == quality)
			return row.text;
	return kQualities[0].text;
}

const std::vector<RecordQuality> &AllRecordQualities()
{
	static const std::vector<RecordQuality> all = {RecordQuality::High, RecordQuality::Indistinguishable,
						       RecordQuality::Lossless, RecordQuality::Advanced};
	return all;
}

int RecordCrf(RecordEncoder encoder, RecordQuality quality, uint32_t width, uint32_t height)
{
	int crf = quality == RecordQuality::Indistinguishable ? 16 : 23;
	if (encoder == RecordEncoder::X264LowCpu)
		crf -= 2;
	const double cross = std::sqrt((double)width * width + (double)height * height);
	const double reduction = (1.0 - std::min(2000.0, cross) / 2000.0) * 10.0;
	return crf - (int)reduction;
}

std::vector<EncoderValue> SimpleEncoderValues(RecordEncoder encoder, int crf, bool qsv_icq)
{
	switch (encoder) {
	case RecordEncoder::X264:
	case RecordEncoder::X264LowCpu:
		return {NumberValue("crf", crf), FlagValue("use_bufsize", true), TextValue("rate_control", "CRF"),
			TextValue("profile", "high"),
			TextValue("preset", encoder == RecordEncoder::X264LowCpu ? "ultrafast" : "veryfast")};
	case RecordEncoder::Amd:
	case RecordEncoder::AmdHevc:
	case RecordEncoder::AmdAv1:
		return {TextValue("rate_control", "CQP"), TextValue("profile", "high"), TextValue("preset", "quality"),
			NumberValue("cqp", crf)};
	case RecordEncoder::Nvenc:
		return {TextValue("rate_control", "CQP"), TextValue("profile", "high"), NumberValue("cqp", crf)};
	case RecordEncoder::NvencHevc:
	case RecordEncoder::NvencAv1:
		return {TextValue("rate_control", "CQP"), TextValue("profile", "main"), NumberValue("cqp", crf)};
	case RecordEncoder::Qsv:
		if (qsv_icq)
			return {TextValue("profile", "high"), TextValue("rate_control", "ICQ"), NumberValue("icq_quality", crf)};
		return {TextValue("profile", "high"), TextValue("rate_control", "CQP"), NumberValue("cqp", crf)};
	case RecordEncoder::QsvAv1:
		return {TextValue("profile", "high"), TextValue("rate_control", "CQP"), NumberValue("cqp", crf)};
	}
	return {};
}

FrameRate SnapFrameRate(double fps)
{
	if (!(fps > 0.0))
		return {60, 1};
	const FrameRate *best = nullptr;
	double best_distance = 0.0;
	for (const FrameRate &rate : kCommonRates) {
		const double value = (double)rate.num / rate.den;
		const double distance = std::fabs(fps - value);
		if (distance <= value * 0.002 && (!best || distance < best_distance)) {
			best = &rate;
			best_distance = distance;
		}
	}
	if (best)
		return *best;
	return {(uint32_t)std::clamp(std::lround(fps), 1L, 1000L), 1};
}

FrameRate FrameRateFromInterval(int64_t interval_100ns)
{
	if (interval_100ns <= 0)
		return {60, 1};
	return SnapFrameRate(10'000'000.0 / (double)interval_100ns);
}

RecordCanvas RecordCanvasFor(FrameRate source, bool lossless)
{
	if (source.num == 0 || source.den == 0)
		source = {60, 1};
	if (lossless)
		return {source, 1};
	const double rate = (double)source.num / source.den;
	const uint32_t divisor = std::max(1u, (uint32_t)std::ceil(100.0 / rate - 1e-9));
	return {{source.num * divisor, source.den}, divisor};
}

const char *RecordExtension(RecordFormat format, RecordQuality quality)
{
	if (quality == RecordQuality::Lossless)
		return "avi";
	return format == RecordFormat::Mkv ? "mkv" : "mp4";
}

const char *RecordOutputId(RecordFormat format, RecordQuality quality)
{
	if (quality == RecordQuality::Lossless)
		return "ffmpeg_output";
	return format == RecordFormat::HybridMp4 ? "mp4_output" : "ffmpeg_muxer";
}

const char *RecordStartText()
{
	return "Start &Recording";
}
const char *RecordStopText()
{
	return "Stop &Recording";
}
const char *RecordSettingsMenuText()
{
	return "Recordin&g Settings...";
}
const char *RecordSettingsTitle()
{
	return "Recording Settings - Yet Another Video Capture Utility";
}
const char *RecordBoxTitle()
{
	return "Recording";
}
const char *RecordNoticeText()
{
	return "Recordings hold the capture with its filters, at its own size and frame rate. Frame generation and scaling are not "
	       "recorded. This message is shown once.";
}
const char *RecordLosslessNote()
{
	return "Lossless recordings are AVI files (UT Video and PCM sound), as OBS makes them.";
}

std::string RecordFieldText(int64_t seconds)
{
	if (seconds < 0)
		seconds = 0;
	char text[48];
	std::snprintf(text, sizeof(text), "REC %lld:%02lld:%02lld", (long long)(seconds / 3600), (long long)(seconds / 60 % 60),
		      (long long)(seconds % 60));
	return text;
}

std::string RecordSavedMessage(const std::string &file_name)
{
	return "Recording saved: " + file_name;
}

std::string RecordStoppedMessage(const std::string &reason)
{
	return "Recording stopped: " + reason;
}

std::string RecordFallbackMessage(RecordEncoder missing)
{
	return std::string("The encoder ") + RecordEncoderText(missing) + " is not available; Software (x264) is used.";
}

std::string RecordFolderError(const std::string &folder)
{
	return "The folder " + folder + " cannot be written to. Choose another in File > Recording Settings....";
}

} // namespace yavcu
```

- [ ] **Step 4: The settings.**
  - **`src/core/settings.h`:**
    - Include `core/record_presets.h` and `<QMap>`.
    - After `bool on_top_click_notice_shown`, add `bool record_notice_shown = false; // plan 27: the one-time notice of File > Start Recording`.
    - After `key_audio_filters`, add `QString key_record = QString::fromLatin1(kDefaultKeyRecord); // File > Start Recording (plan 27)`.
    - Before `PreviewSettings preview;`, add:

```cpp
	// File > Recording Settings... (plan 27, core/record_presets.h): the folder (empty: the user's Videos folder), the format,
	// the encoder and the quality as OBS's Simple mode has them, and each encoder's Advanced settings as libobs's JSON (key: the
	// encoder's ini value).
	QString record_folder;
	RecordFormat record_format = RecordFormat::Mkv;
	RecordEncoder record_encoder = RecordEncoder::X264;
	RecordQuality record_quality = RecordQuality::High;
	QMap<QString, QString> record_advanced;
```

  - **`src/core/settings.cpp`:**
    - In `[view]`, after `on_top_click_notice_shown`, write `put("record_notice_shown", yes(s.record_notice_shown));`. Add `record_notice_shown` to the `; [view]` header line's list.
    - In `[keys]`, after `audio_filters`, write `put("record", s.key_record);`. In the `; [keys]` header line, add `record` to the names and `of File > Start Recording` to the text.
    - A new section `record`, after `reshade` and before `profiles`:

```cpp
	section("record");
	put("folder", s.record_folder);
	put("format", QString::fromLatin1(RecordFormatIniValue(s.record_format)));
	put("encoder", QString::fromLatin1(RecordEncoderIniValue(s.record_encoder)));
	put("quality", QString::fromLatin1(RecordQualityIniValue(s.record_quality)));
	for (RecordEncoder encoder : AllRecordEncoders()) {
		const QString key = QString::fromLatin1(RecordEncoderIniValue(encoder));
		const QString json = s.record_advanced.value(key);
		if (!json.isEmpty())
			put(("advanced_" + key.toStdString()).c_str(), json);
	}
```

    - The header line, before `; [profiles]`:

```
; [record] folder: where File > Start Recording writes; empty: the Videos folder. format: mkv, mp4 or hybrid_mp4. encoder: x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv or qsv_av1. quality: high, indistinguishable, lossless or advanced. advanced_<encoder>: that encoder's Advanced settings as JSON.
```

    - In `FromIni`, after `reshade_last_folder`, read in the style of the renderer key, with warnings `record.format=%1: expected mkv, mp4 or hybrid_mp4; the default is used` (and the same for `encoder` and `quality`, listing their values):
      - `record.folder` as text.
      - `format`, `encoder` and `quality` with their `Parse*`.
      - For each encoder, `record.advanced_<ini>`, when it is present and not empty, into `record_advanced`.
      - `view.record_notice_shown` with `r.flag`.
      - `keys.record` with `r.text`.
  - **`put` takes `const char *`.** The `advanced_` key is built as a `std::string` that lives through the call (as shown). If `put`'s lambda copies the pointer into `QLatin1String` at once, that is enough.
  - **Profiles:** check `src/core/profiles.cpp`'s rule (line 77): the `[record]` keys are copied, and `record_notice_shown` stays this PC's own because of `_notice_shown`. Nothing to change. Add a line to `tests/test_profiles.cpp` that a profile written from settings with `record_encoder = Amd` holds `encoder=amd` in `[record]`.

- [ ] **Step 5: Build and run `unit`.** Expected: every test passes, the new ones included.
- [ ] **Step 6: Commit.** Run `git add` on the files above, then commit with the message `Recording presets, texts and settings (plan 27, task 1)`.

---

### Task 2: OBS's encoder plugins, and the recording canvas (the spike)

**Files:**
- Modify: `src/core/plugin_list.cpp` (`UsedObsPlugins`), `tests/test_plugin_list.cpp` (if it lists the used plugins), `src/engine/engine.h`, `src/engine/engine.cpp`.
- Create: `tests/record_check.cpp`.
- Modify: `tests/CMakeLists.txt` (the new `record` entry).

**Interfaces:**
- **Consumes:** `RecordCanvasFor`, `FrameRate`.
- **Produces:**
  - `bool Engine::recordEncoderAvailable(RecordEncoder) const`.
  - For checks:
    - `bool Engine::setRecordCanvasForCheck(const RecordCanvas *canvas)`: null puts the live-view canvas back.
    - `bool Engine::canvasInfoForCheck(uint32_t *fps_num, uint32_t *fps_den, int *format)`: `format` is `video_format` as an int.
    - `uint64_t Engine::lastStartMsForCheck() const`: how long the last `start` took, in milliseconds.

- [ ] **Step 1: Load the plugins.**
  - `UsedObsPlugins()` becomes `{"win-dshow", "win-wasapi", "obs-filters", "obs-vst", "obs-vst3", "nv-filters", "obs-x264", "obs-ffmpeg", "obs-nvenc", "obs-qsv11", "obs-outputs"}`.
  - Update the comment in `engine.cpp` (lines 582 to 585) to say why each new one is there: OBS's encoders and the file outputs for File > Start Recording, plan 27.
  - Update any unit test or ui check line that lists the used plugins. The Help > Plugins dialog's rows then show them as used.
  - Check `obs-ffmpeg`'s load in the engine log: it must not start a VAAPI or network probe on Windows. It runs `obs-amf-test.exe`, and `obs-nvenc` runs `obs-nvenc-test.exe`.
- [ ] **Step 2: `ResetVideo` takes a mode.**
  - Change it to `int ResetVideo(uint32_t width, uint32_t height, uint32_t adapter, const CanvasMode &mode)`, with this struct in the anonymous namespace:

```cpp
// libobs's canvas settings beside its size: the live view's (120 fps, BGRA, sRGB, full range), or a recording's (plan 27: the
// recording canvas's rate, NV12, Rec. 709, partial range, OBS's defaults, so the hardware encoders take their texture path).
struct CanvasMode {
	FrameRate rate{120, 1};
	bool record = false;
};
```

  - `ovi.fps_num` and `ovi.fps_den` come from `mode.rate`.
  - With `mode.record`, use `ovi.output_format = VIDEO_FORMAT_NV12`, `colorspace = VIDEO_CS_709` and `range = VIDEO_RANGE_PARTIAL`. Without it, keep today's BGRA, sRGB and full.
  - `Impl` gains `CanvasMode canvas_mode;`. `start`, `setCanvasSize` and its restore all pass `d->canvas_mode`.
  - `Impl` gains `bool resetCanvasMode(const CanvasMode &mode)`: it calls `ResetVideo` with the current size and adapter. On failure it logs `Could not change the canvas to <num>/<den> fps (<VideoErrorText>)` and resets to the old mode. It returns true when the new mode holds.
  - `recordEncoderAvailable(e)` is `running && obs_get_encoder_codec(RecordEncoderId(e)) != nullptr`.
  - `setRecordCanvasForCheck(canvas)` is `resetCanvasMode(canvas ? CanvasMode{canvas->rate, true} : CanvasMode{})`.
  - `canvasInfoForCheck` uses `obs_get_video_info`.
  - `start` measures itself with `os_gettime_ns()` from before `obs_startup` to the end, into `lastStartMsForCheck`.
- [ ] **Step 3: The `record` check, first part.**
  - `tests/record_check.cpp` follows `tests/engine_check.cpp`'s shape. It has its own `Check`, a report path argument and exit code 1 on any failure; copy the few helpers it needs rather than linking the engine check.
  - It runs from `dist\bin\64bit`, with the engine started in `<temp>\yavcu-record-check` (its log there) under `SilenceChecks` (`engine/check_silence.h`).
  - **Section "encoders (plan 27)":**
    - Prints `encoder <ini>: available|not available` for every encoder.
    - Judges `x264 is available` and `the AMD H.264 encoder is available on an AMD card`. Judge the second only when `engine.adapterName()` contains `AMD Radeon RX`; else print it as not judged.
  - **Section "start-up time (decision 8)":**
    - Starts and stops the engine 5 times with today's plugin list and 5 times with the new one. A check-only static `void SetUsedObsPluginsForCheck(bool with_encoders)` in `plugin_list.cpp` picks the list; default true.
    - Prints `start-up: median <a> ms without the encoder plugins, <b> ms with them (+<b-a> ms)`.
    - Not judged. The controller reads it (decision 8).
  - **Section "recording canvas (spike)":**
    - On the test pattern `setTestPattern(640, 360, 60)`, waits for frames (`engine.tap()` as the engine check does), then reads a pixel row with `canvasPixelForCheck` at 10 points along y = 270 (the bar's strip, as the picture-click check found) and at y = 90.
    - `setRecordCanvasForCheck` with `RecordCanvasFor({60000, 1001}, false)`:
      - judge `the recording canvas is 120000/1001 fps NV12`, from `canvasInfoForCheck`
      - wait 500 ms
      - judge `the frame tap still publishes frames on the recording canvas`: the tap's published count grows by at least 50 in 1 s
      - judge `the picture on the recording canvas matches the live canvas`: the pixels at y = 90 are equal within 2 per channel to the live canvas's, as the background is static
    - `setRecordCanvasForCheck(nullptr)`: judge `the live canvas is back: 120/1 fps BGRA`.
  - **`tests/CMakeLists.txt`:**
    - `add_executable(yavcu_record_check record_check.cpp)`, linked like `yavcu_engine_check` (`yavcu_engine Qt6::Gui d3d11 dxgi`), with `yavcu_common` and the output directory in `dist\bin\64bit`.
    - Compile definition `YAVCU_FFPROBE="${CMAKE_SOURCE_DIR}/obs-studio/.deps/obs-deps-2026-10-23-x64/bin/ffprobe.exe"`. Find the folder with `file(GLOB ...)` on `obs-deps-*-x64` so a newer pack works.
    - `add_test(NAME record COMMAND yavcu_record_check "${CMAKE_BINARY_DIR}/record-check-report.txt" WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")`, with `TIMEOUT 120`.
- [ ] **Step 4: Build and run `record`, `unit`, `engine` and `plugins`.** All pass.
  - **If the picture line fails, stop.** The controller takes it to the owner (the spec's spike rule). Do not loosen the tolerance.
  - Report the start-up line.
- [ ] **Step 5: Commit** with the message `Recording: OBS's encoder plugins and the recording canvas (plan 27, task 2)`.

---

### Task 3: The recorder and the sound forwarder

**Files:**
- Create: `src/engine/recorder.h`, `src/engine/recorder.cpp`, `src/engine/record_audio.h`, `src/engine/record_audio.cpp`.
- Modify: `src/CMakeLists.txt` (the engine list), `src/engine/engine.h`, `src/engine/engine.cpp`, `tests/record_check.cpp`.

**Interfaces:**
- **Produces, in `engine.h`:**

```cpp
// File > Start Recording (plan 27).
struct RecordJob {
	std::string path; // the file to write, UTF-8, extension included (RecordExtension)
	RecordFormat format = RecordFormat::Mkv;
	RecordEncoder encoder = RecordEncoder::X264;
	RecordQuality quality = RecordQuality::High;
	std::string advanced_json; // Advanced: the encoder's own settings (libobs's JSON); empty: the encoder's defaults
	FrameRate source_rate;     // the capture's rate (decision 5); {0, 1}: 60
	int audio_offset_ms = 0;   // the owner's own Audio Sync Offset, without frame generation's automatic part
};
// A recording that ended other than by stopRecording (decision 4).
struct RecordEnd {
	std::string path;
	std::string reason;  // kRecordReason* for the engine's own stops; libobs's error text for a failed one
	bool failed = false; // libobs stopped it with an error
};
```

- **Produces, `Engine` members** (owner thread):
  - `std::string startRecording(const RecordJob &job)`: empty when it runs; else the reason, and nothing is kept and the canvas is the live one.
  - `void stopRecording()`: finishes the file (waits at most 10 s) and puts the live canvas back; does nothing while not recording.
  - `bool recording() const`
  - `std::string recordingPath() const`
  - `uint64_t recordingStartNs() const`
  - `void setRecordAudioOffsetMs(int ms)`
  - `bool takeRecordingEnd(RecordEnd *end)`

- [ ] **Step 1: The sound forwarder.** `engine/record_audio.{h,cpp}`:
  - `void RegisterRecordAudio();`, called in `Engine::start` beside `RegisterTestPattern()`. It registers the source type `yavcu_record_audio`:
    - `type = OBS_SOURCE_TYPE_INPUT`, `output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED`
    - `get_name` returns "YAVCU recording sound"
    - `create` and `destroy` are trivial
  - `class RecordAudio`:
    - `bool start(obs_source_t *from, int offset_ms)` makes the private source (`obs_source_create_private("yavcu_record_audio", "yavcu recording sound", nullptr)`), sets its mixers to 1, volume 1 and monitoring none, and puts it in `obs_set_output_source(2, ...)`. When `from` has `OBS_SOURCE_AUDIO`, it adds the capture callback.
    - `void moveTo(obs_source_t *from)` takes the callback off the old source and puts it on the new one.
    - `void setOffsetMs(int ms)` stores the offset in a `std::atomic<int64_t>` of nanoseconds.
    - `void stop()` removes the callback, empties output channel 2, and releases the source.
    - The callback (`static void OnAudio(void *param, obs_source_t *, const struct audio_data *data, bool muted)`) ignores `muted` (spec: mute changes only what is heard). It builds an `obs_source_audio` from `data`: `data[0..1]`, `frames`, `SPEAKERS_STEREO`, `AUDIO_FORMAT_FLOAT_PLANAR`, 48000, and `timestamp = data->timestamp + offset`. It drops the packet when a negative offset would take the timestamp below 0. Then it calls `obs_source_output_audio(own, &out)`.
    - Comment that the callback runs on the sound source's thread under libobs's `audio_cb_mutex`, so it must not add or remove callbacks.
- [ ] **Step 2: The recorder.** `engine/recorder.{h,cpp}`, `class Recorder`:
  - **`std::string start(const RecordJob &job, uint32_t divisor, uint32_t width, uint32_t height)`.** The canvas must already be the recording canvas.
    - **Lossless:**
      - `obs_output_create("ffmpeg_output", "yavcu recording", settings, nullptr)` with `url` = path, `format_name` avi, `video_encoder` utvideo, `audio_encoder` pcm_s16le
      - `obs_output_set_media(output, obs_get_video(), obs_get_audio())` and `obs_output_set_mixers(output, 1)`
    - **Otherwise, the video encoder:**
      - `obs_video_encoder_create(RecordEncoderId(job.encoder), "yavcu recording video", settings, nullptr)`. For Advanced, `settings` is `obs_data_create_from_json(job.advanced_json)`; if that is null or the JSON is empty, use `obs_data_create()` and log `the Advanced settings of <ini> do not parse; the encoder's defaults are used`. Otherwise it is the `SimpleEncoderValues(job.encoder, RecordCrf(job.encoder, job.quality, width, height), qsv_icq)` written with `obs_data_set_string`, `_int` and `_bool`.
      - `qsv_icq` holds when `obs_get_encoder_properties("obs_qsv11_v2")`'s `rate_control` list has an item `ICQ`.
      - Then `obs_encoder_set_frame_rate_divisor(video, divisor)` and `obs_encoder_set_video(video, obs_get_video())`.
    - **The audio encoder:** `obs_audio_encoder_create(kRecordAudioEncoderId, "yavcu recording audio", {bitrate: 192}, 0, nullptr)` and `obs_encoder_set_audio(audio, obs_get_audio())`.
    - **The output:**
      - `obs_output_create(RecordOutputId(...), "yavcu recording", {path: job.path}, nullptr)`. For `ffmpeg_muxer`, also set `muxer_settings` to "".
      - `obs_output_set_video_encoder(output, video)` and `obs_output_set_audio_encoder(output, audio, 0)`.
    - **Then:**
      - Connect the output's `stop` signal (`signal_handler_connect(obs_output_get_signal_handler(output), "stop", OnStop, this)`).
      - Call `obs_output_start`.
      - On false, return `obs_output_get_last_error(output)` (if empty, `the recording could not start`) after releasing everything.
    - **Every creation that returns null** releases what was made and returns a reason: `the encoder <text> could not be made` or `the recording output could not be made`.
  - **`OnStop`** reads `code` from the calldata (`calldata_int(cd, "code")`) under a mutex:
    - It sets `stopped_ = true`.
    - When `code != OBS_OUTPUT_SUCCESS`, it sets `failed_ = true` and `reason_`:
      - `OBS_OUTPUT_NO_SPACE`: `the disk is full`
      - `OBS_OUTPUT_ENCODE_ERROR`: `the encoder failed`
      - otherwise `obs_output_get_last_error`, or `the recording failed (code <n>)`
    - It notifies a condition variable.
  - **`bool stop()`:** `obs_output_stop`, wait on the condition variable for `stopped_` for at most 10 s, then `release()`. True when it stopped in time; else log `the recording did not finish within 10 s`.
  - **`bool failed(std::string *reason)`:** any thread, under the mutex: `failed_ && !taken_`.
  - **`void release()`:**
    - Disconnects the signal, then releases the output and the encoders.
    - If the output is still active, it calls `obs_output_force_stop` first and waits as `stop()` does.
  - `bool active() const` and `uint64_t startNs() const`.
- [ ] **Step 3: The engine.**
  - `Impl` gains `Recorder recorder; RecordAudio record_audio; std::string record_path; std::deque<RecordEnd> record_ends;`.
  - **`startRecording(job)`:**
    - Refuse with a reason when the engine is not running (`the engine is not running`), when it is already recording (`a recording is already running`), or when there is no source or the video has failed (`there is no picture to record`).
    - Get `canvas = RecordCanvasFor(job.source_rate, job.quality == RecordQuality::Lossless)`.
    - `resetCanvasMode({canvas.rate, true})`. On failure: `the canvas could not be set for recording`.
    - `recorder.start(job, canvas.divisor, canvas_w, canvas_h)`. On failure: `resetCanvasMode({})` and return the reason.
    - `record_audio.start(carrier(), job.audio_offset_ms)`.
    - `record_path = job.path`.
    - Log `recording: <path>, encoder <id>, quality <ini>, canvas <num>/<den> fps (divisor <k>), source <num>/<den>`.
  - **`stopRecording()`:** `record_audio.stop()`, `recorder.stop()`, `resetCanvasMode({})`. Log `recording stopped: <path>`.
  - **`Impl::stopRecordingFor(const char *reason)`:** if recording, `stopRecording()` and push `RecordEnd{path, reason, false}`.
    - It is called first in `setCapture` and `setTestPattern` (`kRecordReasonSource`), `clearCapture` (`kRecordReasonSource`), `stop` (`kRecordReasonClosing`), and `setCanvasSize` when the size differs from the canvas's (`kRecordReasonSize`).
  - **`replaceSound`:** when recording, it calls `record_audio.moveTo(carrier())` after the new carrier is set.
  - **`takeRecordingEnd(end)`:**
    - First, if `recorder.failed(&reason)`: `record_audio.stop()`, `recorder.release()`, `resetCanvasMode({})`, and push `{path, reason, true}`.
    - Then pop the oldest queued end into `*end` and return true; false when none.
  - **`recording()`** is `recorder.active()`. **`recordingStartNs()`** is the recorder's. **`setRecordAudioOffsetMs`** forwards to the forwarder.
  - **Thread safety:** none of these are called off the owner thread except the recorder's signal handler, which only touches its own mutex-guarded fields.
- [ ] **Step 4: The `record` check, second part** (`tests/record_check.cpp`). Every file goes in `<temp>\yavcu-record-check\files`, which is removed at the end.
  - **`Probe(path)`:**
    - Runs `YAVCU_FFPROBE -v error -count_frames -show_entries stream=codec_type,codec_name,width,height,nb_read_frames -of csv=p=0 "<path>"` with `CreateProcessW` and `CREATE_NO_WINDOW`, its output through a pipe, at most 30 s.
    - Returns rows `{type, codec, width, height, frames}`. For audio rows, width, height and frames are empty.
  - **Section "recording (plan 27)",** on `setTestPattern(640, 360, 30, true)` (silent sound, so a real audio carrier):
    - x264, High, MKV, 5 s. Judge `x264 to MKV: one H.264 video stream of 640x360 with 150 +- 6 frames and one AAC audio stream`.
    - The same with Hybrid MP4 (judged the same, `x264 to Hybrid MP4: ...`).
    - The same with MP4.
    - x264 Indistinguishable to MKV, 2 s: the file exists and has `60 +- 6` frames.
    - Lossless, 2 s: `utvideo` and `pcm_s16le`, 60 +- 6 frames.
    - Advanced with `advanced_json = "{\"rate_control\": \"CBR\", \"bitrate\": 2500}"`, 2 s: the file exists with H.264.
    - When the AMD H.264 encoder is available: AMD to MKV, 3 s, H.264 with 90 +- 6 frames.
  - **Section "the canvas while recording":**
    - During the first recording, `canvasInfoForCheck` reads 120/1 fps NV12 (30 fps × 4).
    - After `stopRecording`, it reads 120/1 BGRA.
  - **Section "engine calls that stop a recording":**
    - Start x264 to MKV; after 1 s, `setCanvasSize(1280, 720)`.
    - Judge `a new canvas size stops the recording with "the picture size changed"`: `takeRecordingEnd` gives that reason with `failed == false`, `recording()` is false, the file probes with at least 20 frames, and the canvas is 120/1 BGRA at 1280x720.
    - The same with `setTestPattern` again (`the capture source changed`).
    - Judge `a second takeRecordingEnd gives nothing`.
  - **Section "refusals":**
    - A path in a folder that does not exist (`<temp>\yavcu-record-check\missing\x.mkv`) gives a non-empty reason, `recording()` false, and the canvas still 120/1 BGRA.
    - `startRecording` while recording gives `a recording is already running`.
    - Print every reason text.
  - **Section "the recording's sound is not the live sound's level":**
    - `setVolume(0)` and `setMuted(true)` during an x264 recording of `setTestPattern(640, 360, 30, true)`, 2 s.
    - The probe still has an AAC stream. Its level is not judged (the pattern is silent); the live check's sync test judges the sound.
  - **Every section prints its duration.** The whole entry stays under 120 s.
- [ ] **Step 5: Build and run `record`, `engine`, `selftest` and `ui`.** All pass. `engine` and `ui` show nothing changed for the live view.
- [ ] **Step 6: Commit** with the message `Recording: the recorder, the sound forwarder and the record check (plan 27, task 3)`.

---

### Task 4: The Recording Settings dialog

**Files:**
- Create: `src/ui/properties_keyboard.h`, `src/ui/properties_keyboard.cpp`, `src/ui/record_dialog.h`, `src/ui/record_dialog.cpp`.
- Modify: `src/ui/filter_panel.cpp`, `src/CMakeLists.txt`.

**Interfaces:**
- **Consumes:** `Engine::recordEncoderAvailable`, and the `Settings` record fields.
- **Produces:**
  - `RecordDialog(const Settings &settings, Engine &engine, QWidget *parent)`.
  - `void RecordDialog::apply(Settings *settings) const`: writes the five fields.
  - For checks: `QWidget *RecordDialog::propertiesViewForCheck() const`.

- [ ] **Step 1: Move the filter panel's keyboard fixes.**
  - `ui/properties_keyboard.{h,cpp}` gets the free functions `FilterPanel::fixControls` uses: `Container`, `FixInfoTexts`, `NameRows` with their helpers, `kIconTexts`, and the button text loop.
  - The entry point is `void FixPropertiesKeyboard(OBSPropertiesView *view, QObject *wheel_filter);`. It installs `wheel_filter` as the event filter on spin boxes, sliders and combo boxes, as `fixControls` does.
  - Also move `FilterPanel::eventFilter`'s wheel rule into `bool IgnorePropertiesWheel(QObject *watched, QEvent *event)`.
  - `FilterPanel::fixControls` calls `FixPropertiesKeyboard(view_, this)`, then does its own Status and button parts. `FilterPanel::eventFilter` calls `IgnorePropertiesWheel`.
  - No behaviour of the filter windows changes: `filters` and the ui check's filter sections must pass unchanged.
- [ ] **Step 2: The dialog.** A modal `QDialog`, title `RecordSettingsTitle()`, object name `recordDialog`, built with a `QFormLayout`:
  - **Folder row:**
    - `&Folder:` is a `QLineEdit` (object name `recordFolder`; empty shows the placeholder of the Videos folder's path, `QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)`).
    - `&Browse...` (`recordBrowse`) opens `QFileDialog::getExistingDirectory(this, tr("Recording Folder"), current)`.
  - **`F&ormat:`** is a `QComboBox` (`recordFormat`) of `AllRecordFormats()` texts.
  - **`&Encoder:`** is a `QComboBox` (`recordEncoder`) of the available encoders' texts (`engine.recordEncoderAvailable`).
    - When the saved encoder is not available, the first row is x264 and the saved one is not listed.
    - Saving then writes x264 (the fallback the spec makes at start, shown here at once).
  - **`&Quality:`** is a `QComboBox` (`recordQuality`) of `AllRecordQualities()` texts.
  - **The Lossless note** (`recordLosslessNote`) is a read-only `QLabel` with selectable text, a tab stop (`Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse`, `setFocusPolicy(Qt::StrongFocus)`), shown only with Lossless. With Lossless, Format is disabled.
  - **The Advanced panel**, shown only with Advanced:
    - An `OBSPropertiesView(OBSData(settings), RecordEncoderId(encoder), (PropertiesReloadCallback)obs_get_encoder_properties, 170)`. Its settings are `obs_encoder_defaults(id)` with the saved JSON applied (`obs_data_apply`). Object name `recordAdvanced`, accessible name `Encoder settings`, `SetDeferrable(false)`, focus policy `NoFocus` (as the filter panel's), and `FixPropertiesKeyboard(view, this)` after every `PropertiesRefreshed`.
    - `&Defaults` (`recordDefaults`) rebuilds the panel from the encoder's defaults.
    - A change of encoder rebuilds the panel for the new encoder from its own saved JSON.
    - Each encoder's edited JSON is kept in the dialog until OK, so switching away and back keeps the edits.
  - **Buttons:** a `QDialogButtonBox` with OK and Cancel. OK writes the fields through `apply`, including `record_advanced[ini] = obs_data_get_json(settings)` for every encoder whose panel was shown.
  - **Tab order:** Folder, Browse, Format, Encoder, Quality, the Lossless note when shown, the panel's controls when shown, Defaults when shown, OK, Cancel.
  - **Geometry:** none is stored (spec). The dialog takes its size hint.
- [ ] **Step 3: Build, then run `unit`, `filters` and `ui`.** They pass; the dialog is not reached yet.
- [ ] **Step 4: Commit** with the message `Recording: the Recording Settings dialog; the properties view's keyboard fixes shared (plan 27, task 4)`.

---

### Task 5: The window: menu, key, field, notice and stops

**Files:**
- Create: `src/ui/main_window_record.cpp`, `src/app/ui_check_record.cpp`.
- Modify:
  - `src/ui/main_window.h`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/main_window_screenshots.cpp` (the key list), `src/ui/settings_dialog.{h,cpp}` (a 7th key row), `src/ui/main_window.cpp` (poll, close, restart), `src/ui/main_window_status.cpp` (the field).
  - `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`.

**Interfaces:**
- **Consumes:** `Engine::startRecording`, `stopRecording`, `recording`, `recordingPath`, `recordingStartNs`, `takeRecordingEnd` and `setRecordAudioOffsetMs`; `RecordDialog`; the presets' texts.
- **Produces, `MainWindow`:**
  - `void toggleRecording()`.
  - For checks:
    - `QString recordFieldTextForCheck() const`
    - `bool recordingForCheck() const`
    - `QString lastRecordFileForCheck() const`
    - `void setRecordFolderForCheck(const QString &)`
    - `void setRecordNoticeShownForCheck(bool)`
    - `RecordDialog *openRecordDialogForCheck()`: opens the dialog modeless for the check (not while recording), returned for inspection and closing.

- [ ] **Step 1: The menu and the key.**
  - In `buildMenus`, after `source_action`:
    - `record_action_ = file->addAction(tr(RecordStartText()))`, object name `record`, connected to `toggleRecording`.
    - `record_settings_action_ = file->addAction(tr(RecordSettingsMenuText()))`, object name `recordSettings`. It opens `RecordDialog(settings_, engine_, this)`; on accept, `dialog.apply(&settings_)` and `scheduleSave()`. It is disabled while recording (spec), and enabled again wherever the menu text goes back to `Start &Recording`.
  - The key: add `record` as the 7th entry of every key array in `main_window_screenshots.cpp` (the settings field, the ini name `record`, the action `record_action_`) and to `ScreenshotKeys` and the Settings dialog's rows, with the row text `Start or stop recording`. Follow the existing 6 exactly, including the conflict check in `shortcutUses()`.
  - The preview window gets nothing.
- [ ] **Step 2: Starting and stopping.** In `ui/main_window_record.cpp`:
  - **`toggleRecording()`:**
    - **While recording:**
      - `engine_.stopRecording()`.
      - `feedback(RecordSavedMessage(<file name of the path>))`.
      - Remember the path in `last_record_file_`.
      - Update the menu text and the field.
    - **Otherwise:**
      - **The folder:** `settings_.record_folder`, or else the Videos folder. If it is missing or not writable (a temporary file `yavcu-write-test.tmp` created and removed), show `QMessageBox::warning(noticeParent(), RecordBoxTitle(), RecordFolderError(folder))`, posted like the other boxes (`QTimer::singleShot(0, ...)`), and return. A check's window appends the text to `noticesForCheck()` instead.
      - **The encoder:** when `!engine_.recordEncoderAvailable(settings_.record_encoder)`, use x264 and `feedback(RecordFallbackMessage(saved))`. The setting is not changed.
      - **The name:** `os_generate_formatted_filename(RecordExtension(...), true, kRecordFileNameFormat)`, freed with `bfree`, joined to the folder with `QDir::filePath`.
      - **The job:**
        - `job.source_rate = recordSourceRate()` (decision 5)
        - `job.audio_offset_ms = settings_.audio_sync_offset_ms`
        - `job.advanced_json = settings_.record_advanced.value(ini).toStdString()`
      - **Start:** `const std::string reason = engine_.startRecording(job)`. If not empty, show a posted box `QMessageBox::warning(noticeParent(), RecordBoxTitle(), reason)` (a check's window appends it to `noticesForCheck()`) and return.
      - **Then:**
        - `showRecordNoticeOnce()`, as `showOnTopClickNoticeOnce` with `record_notice_pending_` added to `queueOlderNotices` and `showOlderNotice`, and the title `RecordBoxTitle()`.
        - Set the menu text to `RecordStopText()`, show the field, and start a 1 s `QTimer` (`record_timer_`) that updates the field to `RecordFieldText((os_gettime_ns() - engine_.recordingStartNs()) / 1e9)`.
  - **The audio offset:** `applyAudioDelay` (`main_window_video.cpp`) also calls `engine_.setRecordAudioOffsetMs(settings_.audio_sync_offset_ms)` whenever the owner's offset changes.
  - **`Recordin&g Settings...`** is disabled while recording and enabled again when it ends (spec).
- [ ] **Step 3: The field.**
  - In `buildStatusBar`, `record_label_ = make(tr("Recording"))` with object name `recordField`, before `output_label_`, hidden when not recording.
  - `statusTexts()` includes it only while it is visible. Check that every existing check reading `statusTexts()` with a fixed count still passes; if one counts the fields, it runs without a recording, so it is unchanged.
- [ ] **Step 4: Ends and stops.**
  - **`poll()`:** `RecordEnd end; while (engine_.takeRecordingEnd(&end))`:
    - `feedback(RecordStoppedMessage(end.reason))`
    - remember the file
    - a `failed` end also gives a posted `QMessageBox::warning(noticeParent(), RecordBoxTitle(), RecordStoppedMessage(end.reason))` (a check's window appends it)
    - then reset the menu text, the field and the timer
  - **Since the engine stops the recording itself** for a source change, a size change and its own stop, the window needs nothing more for those.
  - **`requestRestart()`** (Preferred GPU and profiles): when recording, `engine_.stopRecording()` first, then `feedback(RecordStoppedMessage(kRecordReasonRestart))`.
  - **`closeEvent`:** when recording and not already closing, `engine_.stopRecording()` before the settings are saved (the file is finished before the program quits).
- [ ] **Step 5: The ui check section.** `src/app/ui_check_record.cpp`, `void CheckRecording(CheckContext &ctx)` (match the signature of the other sections in `ui_check_sections.h`). Add it in `ui_check.cpp` after the picture-click section, printing its duration. The window runs on the test pattern (640x360, 30 fps, no sound), recording into `<the check's temp>\record`, which is removed at the end.
  - **The menu:** the File menu's entries in order are Capture Source..., Start Recording, Recording Settings..., Settings..., Profile, Exit. Update the existing File menu line if it lists them. Judge that every File entry has an access key and no two share one.
  - **The key:** the Settings dialog has a row `Start or stop recording` holding `Ctrl+R`.
  - **Start:**
    - `toggleRecording()`: `recordingForCheck()` is true, the menu text is `Stop &Recording`, the field reads `REC 0:00:0x` within 1.5 s and `REC 0:00:02` or more after 2.5 s.
    - `noticesForCheck()` got the notice text once. A second start in the same check does not add it again.
  - **The menu while recording:** `recordSettings` is disabled while recording and enabled again after the stop.
  - **Stop:** `toggleRecording()` gives `Recording saved: <name>.mkv` in the status bar. The file exists in the check's folder with more than 10 kB, and its name matches `^\d{4}-\d{2}-\d{2} \d{2}-\d{2}-\d{2}\.mkv$`.
  - **A source change stops it:** start, then the check's own way of making a new capture source (the test pattern again; reuse the helper of the capture-source section). Judge the message `Recording stopped: the capture source changed` and that recording is off.
  - **The folder refusal:** `setRecordFolderForCheck("<temp>\\missing\\deeper")`; `toggleRecording()` does not record, and `noticesForCheck()` has `RecordFolderError(...)`.
  - **The dialog's keyboard:**
    - Tab order: Folder, Browse, Format, Encoder, Quality, then OK and Cancel (Advanced off).
    - With Quality set to Lossless, Format is disabled and the note is the next tab stop after Quality.
    - With Advanced, the panel `recordAdvanced` appears, its first control is reached by Tab after Quality, and Defaults is after the panel.
    - Every label has an access key and no two share one.
    - Cancel changes nothing in the settings.
  - **The check stays silent and never takes the focus** (as every section).
- [ ] **Step 6: Build and run the full `.\build.bat`.** All entries pass, apart from the known flaky lines (rerun once, report both runs). Report the ui check's total time and the new section's.
- [ ] **Step 7: Commit** with the message `Recording: File > Start Recording, its key, the REC field and the notices (plan 27, task 5)`.

---

### Task 6: The self-test section and the live check's `--record`

**Files:**
- Modify: `src/app/selftest.cpp` (or a new `src/app/selftest_record.{h,cpp}` if `selftest.cpp` has grown past its siblings), `src/app/ui_check_live.cpp`, `scripts/run-check.ps1`, `src/CMakeLists.txt`.

- [ ] **Step 1: The self-test.**
  - After the existing section that runs the output stage on the test pattern and judges its frames and picture, run the same measurement once more while a recording runs: x264, High, MKV, into `<temp>\yavcu-selftest-record`, removed after.
  - Judge `while recording, the output stage presents as many frames (within 5 %) and the same picture as without`. Print both counts.
  - In `selftest-d3d12` and `selftest-d3d10` the section runs too (the recording is libobs's, the output stage is the one under test).
  - Print its duration; it may add at most 15 s.
- [ ] **Step 2: The live check.**
  - `--record <encoder ini value>` is the last of the trailing flags (after `--sync-test`). An unknown value ends with exit code 2, listing the values.
  - `run-check.ps1 -Record <value>`; its refusal outside live mode is `-Record applies to the live mode only and takes an encoder: x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv or qsv_av1. The check was not started.`, in the style of `-Gpu`'s.
  - **The run:**
    - Starts the recording when the measuring period starts (High, MKV, into `%TEMP%\yavcu-live-record`) and stops it when the period ends.
    - Probes the file with ffprobe (`<program folder>\..\..\obs-studio\.deps\obs-deps-*-x64\bin\ffprobe.exe`, found with a glob; when it is missing, `record:` says so and the judging line fails).
    - Prints `record: <file> <frames> frames <bytes> bytes, encoder <id>, canvas <num>/<den> fps divisor <k>`.
    - Judges `the recording has the capture's rate × the period's seconds frames (within 5 %)`, then deletes the file.
  - **With `--sync-test`:** the sync test runs during the recording. The file's flash and beep are not compared by the check; the owner's step does that by ear and eye. Say so in the printed line.
  - **Nothing here is run by the implementer.** Build only, and try the refusal (`run-check.ps1 -Record x264` without the live mode: exit 4).
- [ ] **Step 3: Build, then run `selftest`, `selftest-d3d12` and `selftest-d3d10`.** They pass (known flaky lines as listed).
- [ ] **Step 4: Commit** with the message `Recording: the self-test's recording section and the live check's --record (plan 27, task 6)`.

---

### Task 7: HANDOFF, the spec, and the full build

**Files:**
- Modify: `HANDOFF.md`, `docs/superpowers/specs/2026-12-05-recording-design.md`, `docs/superpowers/specs/2026-11-14-yavcu-design.md`.

- [ ] **Step 1: The first spec.**
  - Line 24 (`Live view only. No recording, no streaming.`) gets ` Recording was added by plan 27 (2026-12-05-recording-design.md).`
  - Line 35's out-of-scope list loses `Recording`.
- [ ] **Step 2: The recording spec.**
  - Add a `## Built` section: what plan 27 built, the measured start-up cost (Task 2's line), and the record check's figures.
  - Make sure the spec's `quality` values read `high|indistinguishable|lossless|advanced` (decision 2).
- [ ] **Step 3: HANDOFF.md.**
  - **A new paragraph at the top** (the plans' paragraphs are newest first), in the style of plan 26's:
    - the branch, the spec and the plan
    - what the owner gets, with the exact texts
    - how it works: the canvas, the forwarder and the engine's stop rule
    - the checks and their figures
    - the start-up cost
    - known limits:
      - the live view's wait is longer during Lossless recordings
      - NVENC and QSV are untried
      - the test pattern's recordings have a silent audio track
      - window, display and game capture record at 60
  - **The owner's step:** record a minute of a game with AMD and with x264, play both back, and listen for sync.
  - **The live runs for the controller:** `run-check.ps1 -Record amd` and `-Record x264`, each with `-SyncTest`.
  - **Next plans:** recording is done; streaming and replay buffer are not planned.
- [ ] **Step 4: Run the full `.\build.bat`.** All ten entries pass (known flaky lines rerun once).
- [ ] **Step 5: Commit** with the message `HANDOFF: plan 27 recording built on plan-27-recording`.
