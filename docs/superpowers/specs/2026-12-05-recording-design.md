# Recording: design

Date: 2026-12-05. Plan 27. The owner asked for a Record option with OBS's encoders (x264, AMD, NVIDIA, Intel) and OBS's
presets. Design approved by the owner on 2026-12-05. This changes the first spec's scope
(`2026-11-14-yavcu-design.md`, "Live view only. No recording, no streaming.").

Background:
- Everything recording needs is already built by `scripts\build-obs.ps1` and copied into `dist\` by
  `scripts\make-dist.ps1`:
  - obs-x264
  - obs-ffmpeg, which holds AMD's AMF encoders, `ffmpeg_aac`, `ffmpeg_muxer` and `ffmpeg_output`
  - obs-nvenc
  - obs-qsv11
  - obs-outputs (`mp4_output`)
  - the FFmpeg DLLs, `libx264-164.dll` and `obs-ffmpeg-mux.exe`
- The program does not load these plugins: they are not in `UsedObsPlugins()` (`src/core/plugin_list.cpp`).
- No code makes an encoder or an output.
- libobs's canvas is set up for the live view (`ResetVideo` in `src/engine/engine.cpp`): 120/1 fps, BGRA, sRGB, full
  range, the source's size, reset whenever that size changes.
- The picture reaches the screen through the frame tap (`obs_get_main_texture`), not through libobs's video output, so
  that output is free for an encoder.
- The capture's sound is kept out of every mix (`obs_source_set_audio_mixers(c, 0)`). Its sync offset includes the
  automatic delay for frame generation.

## Decisions (owner, 2026-12-05)
- Settings as OBS's Simple output mode (encoder, quality, format), plus an Advanced quality that shows the encoder's own OBS
  settings panel.
- A recording has the source's own frame rate.
- Formats: MKV (the default), MP4, Hybrid MP4.
- What is recorded is the capture with its Video Filters and deinterlacing, at the source's own size: libobs's canvas, as
  OBS records. Frame generation and scaling are not recorded.

## What the owner gets
- **File menu**, after `&Capture Source...` and before the next separator:
  - `Start &Recording` (object name `record`; the same action reads `Stop &Recording` while recording). Its default key is
    Ctrl+R, which can be changed in the key list as `[keys] record=`.
  - `Recordin&g Settings...` (object name `recordSettings`).
  - The access keys are R and G because the File menu already uses S (Capture Source), T (Settings), P (Profile) and X
    (Exit). (Changed by plan 27's decision 1.)
  - The preview window's menus do not get these entries.
- **Start Recording:**
  - Writes a file named `YYYY-MM-DD hh-mm-ss.<ext>` (OBS's default name format `%CCYY-%MM-%DD %hh-%mm-%ss`, through
    `os_generate_formatted_filename`) in the chosen folder.
  - If the folder is missing or can't be written, or no encoder can be made, nothing starts and a box (title `Recording`)
    gives the reason.
  - The first time a recording starts on this PC, a box (title `Recording`) says once: `Recordings hold the capture with
    its filters, at its own size and frame rate. Frame generation and scaling are not recorded. This message is shown once.`
    (`[view] record_notice_shown`).
- **While recording:**
  - The status bar shows a field `REC h:mm:ss`, updated once a second (object name `recordField`).
  - Recording Settings... is grey.
- **When a recording ends**, the status bar message is `Recording saved: <file name>`. If libobs ends it (disk full, an
  encoder error), the message is `Recording stopped: <libobs's reason>` and a box gives the same text.
- **Things that would reset libobs's canvas stop the recording first**, with the status message
  `Recording stopped: <reason>` before the change goes ahead:
  - a different capture source: `the capture source changed`
  - a new picture size: `the picture size changed`
  - a profile switch that restarts the program: `the program is restarting`, after the profile question
  - Exit: the recording stops and the file is finished when the close goes ahead; no message is shown, the window closes
  - A Preferred GPU restart stops the recording only when the close goes ahead (after the close question, if there is one).
  - Changing the Renderer, the scaling, frame generation or the filters does not stop it.
- **Recording Settings dialog** (title `Recording Settings - Yet Another Video Capture Utility`, modal, owned by the main
  window). Every control has a label with an accelerator, and the Tab order is top to bottom:
  - `&Folder:`, a line edit plus `&Browse...` (a folder picker). The default is the user's Videos folder.
  - `F&ormat:`: `MKV (.mkv)`, `MP4 (.mp4)`, `Hybrid MP4 (.mp4)`.
  - `&Encoder:`: only the encoders libobs lists (a probe that fails leaves its encoder out), with OBS's Simple mode
    names, in this order:
    - `Software (x264)`
    - `Software (x264 low CPU usage preset, increases file size)`
    - `Hardware (AMD, H.264)`, `Hardware (AMD, HEVC)`, `Hardware (AMD, AV1)`
    - `Hardware (NVENC, H.264)`, `Hardware (NVENC, HEVC)`, `Hardware (NVENC, AV1)`
    - `Hardware (QSV, H.264)`, `Hardware (QSV, AV1)`
  - `&Quality:`:
    - `High Quality, Medium File Size`
    - `Indistinguishable Quality, Large File Size`
    - `Lossless Quality, Tremendously Large File Size`
    - `Advanced`
  - With Lossless, Format is grey and a note says `Lossless recordings are AVI files (UT Video and PCM sound), as OBS makes
    them.` The note is a tab stop with selectable text, as the filter window's notes are.
  - With Advanced, the encoder's own settings panel shows under the quality (OBS's properties view, from
    `obs_get_encoder_properties`, with plan 15's keyboard fixes) and `&Defaults` resets it.
  - Then OK and Cancel. OK saves the settings.
- **Settings:** a `[record]` section with:
  - `folder=<path>`. Empty means the Videos folder.
  - `format=mkv|mp4|hybrid_mp4`. Default mkv.
  - `encoder=x264|x264_lowcpu|amd|amd_hevc|amd_av1|nvenc|nvenc_hevc|nvenc_av1|qsv|qsv_av1`. These are OBS's Simple mode
    values. The default is x264; an encoder that isn't available falls back to x264 when recording starts, with a status
    message.
  - `quality=high|indistinguishable|lossless|advanced`. Default high. (Not `hq`: OBS's own ini calls Indistinguishable
    "HQ"; plan 27's decision 2.)
  - `advanced_<encoder>=<settings JSON>`.

  A bad value reads as its default with a warning in the log, like every section. Profiles copy the whole section.

## How it works

### Plugins
- `UsedObsPlugins()` gains `obs-x264`, `obs-ffmpeg`, `obs-nvenc`, `obs-qsv11` and `obs-outputs`. Help > Plugins then lists
  them as used.
- Loading obs-ffmpeg, obs-nvenc and obs-qsv11 runs their encoder probes (`obs-amf-test.exe`, `obs-nvenc-test.exe`,
  `obs-qsv-test.exe`), so the start-up time is measured with and without them. If they add more than 300 ms, they load
  the first time Recording Settings opens or a recording starts (`obs_open_module` and `obs_init_module`) instead of at
  start-up.

### The canvas while recording
- `ResetVideo` takes the frame rate, the output format, the colorspace and the range as parameters.
- Without a recording it is called as today: 120/1, BGRA, sRGB, full.
- `Engine::startRecording` resets the canvas before the output starts:
  - Rate: the source's rate times k, where k is the smallest whole number that gives at least 100 fps. 60 gives 120 (k 2),
    59.94 gives 120000/1001 (k 2), 30 gives 120 (k 4), 50 gives 100 (k 2), 24 gives 120 (k 5), 144 gives 144 (k 1). The
    live view keeps a tick of about 8 ms.
  - Format NV12, Rec. 709, partial range: OBS's defaults, so the hardware encoders take their GPU texture path.
  - The video encoder gets `obs_encoder_set_frame_rate_divisor(k)`.
- Lossless is the exception. OBS's `ffmpeg_output` encodes the canvas's raw frames and has no divisor, so during a
  Lossless recording the canvas runs at the source's own rate (k 1). The live view then waits up to one source frame
  instead of about 8 ms.
- The source's rate:
  - A capture card or the test pattern: the rate the program measured (the output stage's capture interval). If nothing
    has been measured yet, the set frame interval is used.
  - Window, display and game capture draw at every canvas tick, so a measured rate means nothing there. Those record at
    60.
  - The rate is snapped to the nearest common rate (23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60, 72, 75, 90, 100,
    119.88, 120, 144, 165, 240) within 0.2 %, or else rounded to a whole number.
- When the output has stopped, the canvas goes back to the live-view settings.
- Both resets keep the source's size and the Preferred GPU.
- The rate and k come from a pure function in `src/core/record_presets.{h,cpp}`, `RecordCanvasFor`.
- **First task, a spike:** confirm that the frame tap gets the same picture with the recording canvas (NV12, 709,
  partial, 119.88 fps). If it doesn't, the plan stops and comes back to the owner.

### The sound
- The capture's source keeps mixers 0, and its sync offset still includes frame generation's automatic delay.
- A program-internal audio-only source `yavcu_record_audio` (not listed as a filter or a source type; made like the sync
  beep) is put on mixer 1 while recording.
- An audio capture callback on the sound source (the capture's source, or the app-audio source of window, display and
  game capture) re-sends each packet into `yavcu_record_audio` with its timestamp moved by the owner's own Audio Sync
  Offset only, not the automatic part.
- The callback gets the packet with the source's own timestamp, before libobs's timing adjustment. So it times each
  packet as libobs times the source's own sound (`source_output_audio_data` and `obs_source_update_async_video` in
  `obs-source.c`). Otherwise the recording's sound would not be in step with its picture (plan 27, task 3):
  - A timestamp within 2 s of `os_gettime_ns()` (libobs's `MAX_TS_VAR`) is on libobs's own clock. That covers the test
    pattern and WASAPI's sound of window, display and game capture. libobs uses it as it is, so the packet is sent on with
    only the offset added.
  - Any other timestamp is on a source clock. A capture card's DirectShow stream time starts near 0 when the source opens.
    For a source of asynchronous video, libobs moves such a packet by the source's timing adjustment: the canvas time at
    which the newest frame was shown, less that frame's timestamp. The frame tap reads the same difference when the frame
    is selected (`FrameTap::sourceTimingAdjust`), and the packet is sent on with that difference plus the offset.
  - Sent on with the source's own timestamp, a source-clock packet would be placed by the private source by its arrival
    time instead: its first packet resets the timing, which cancels the offset and loses the line-up with the picture.
  - Until the first frame there is no such difference, so source-clock packets are dropped. The log says so once per
    recording, and the drops are counted and logged when the recording stops.
  - A packet whose timestamp the offset would take below 0 is dropped.
  - The private source's own smoothing then joins the packets, as for any source on libobs's clock.
- libobs calls an audio capture callback with the source's sound after its filters and before its volume
  (`source_output_audio_data` in `obs-source.c`). So the recording's sound is at full level: the volume slider and mute
  change only what is heard. No check judges the level: the test pattern is silent, so the record check only judges that
  the sound track is still there with the volume at 0 and muted. The live check's sync test and the owner's step cover
  the sound itself.
- The audio encoder is `ffmpeg_aac` at 192 kb/s (OBS 33's Simple mode recording), track 1.
- The test pattern without sound has no carrier with sound. Its recordings still have a sound track, of silence, because
  libobs mixes output channel 2 (plan 27's decision 6).

### The recorder
`src/engine/recorder.{h,cpp}` owns the video encoder, the audio encoder and the output. `start(const RecordJob &)` returns an
empty string or the reason it can't start. It also has `stop()` (which waits for the output's stop signal, at most 10 s),
`active()`, `startNs()` (when the output started) and `failed()`, which gives libobs's last error once libobs has stopped the
output by itself (the engine then queues a `RecordEnd` with `failed` set).

Simple mode follows OBS's `frontend/utility/SimpleOutput.cpp`. The mapping is ported into `record_presets` and noted as
taken from OBS (GPL-2.0, like this program):
- Encoder ids:
  - x264 and x264 low CPU → `obs_x264`
  - AMD → `h264_texture_amf`, `h265_texture_amf`, `av1_texture_amf`
  - NVENC → `obs_nvenc_h264_tex`, `obs_nvenc_hevc_tex`, `obs_nvenc_av1_tex`
  - QSV → `obs_qsv11_v2`, `obs_qsv11_av1`
- The CRF is `CalcCRF(23)` for High Quality and `CalcCRF(16)` for Indistinguishable, with OBS's resolution adjustment.
- Encoder settings:
  - x264: `rate_control` CRF, `crf`, `use_bufsize` true, `profile` high, and `preset` veryfast (ultrafast for x264 low
    CPU, whose CRF is 2 lower)
  - AMD: `rate_control` CQP, `cqp`, `profile` high, `preset` quality
  - NVENC H.264: `rate_control` CQP, `cqp`, `profile` high. NVENC HEVC and AV1: the same with `profile` main.
  - QSV: `profile` high. H.264 uses `rate_control` ICQ and `icq_quality` when the encoder lists ICQ, else CQP and
    `cqp`. AV1 always uses CQP and `cqp`.
- Lossless (OBS's `LoadRecordingPreset_Lossless`): an `ffmpeg_output` writing AVI with `utvideo` and `pcm_s16le`.
- Advanced: the saved JSON goes to `obs_video_encoder_create` as it is.
- AMD H.264 with a frame rate divisor above 1 records without B-frames (`bf` 0, in Simple and Advanced alike;
  `RecordNeedsNoBFrames`). OBS 33.0.1's `texture-amf.cpp` shifts each packet's decode time by a fixed number of
  timestamp units, which assumes one unit per frame. With a divisor, a frame is several units, so the B-frames get a
  decode time after their display time and the muxer drops them (plan 27, task 3).
- Outputs:
  - MKV and MP4: `ffmpeg_muxer` with the `path` ending .mkv or .mp4
  - Hybrid MP4: `mp4_output`

## Not included
- Streaming, replay buffer, pause, split files, more audio tracks, recording the shown picture.
- OBS's settings import.

## Checks
- **unit:**
  - `RecordCanvasFor` for 60, 59.94, 30, 50, 24, 144 and 0
  - the Simple mode mapping for every encoder and quality, `CalcCRF` included
  - the `[record]` section's round trip and bad values
- **engine:** record 5 s of the test pattern with `obs_x264` to MKV and to Hybrid MP4, then open each file with the
  FFmpeg DLLs. Judge that there is 1 video stream, the codec is H.264, the size is the canvas, and there are rate × 5 ± 3
  frames.
- **selftest** (d3d11, d3d12, d3d10): a section runs the output stage while a recording canvas is set. Its frame and
  picture results must match the section without it.
- **ui:** the menu entries and their states, the dialog's Tab order and greying, the `REC` field, a source change
  stopping the recording, and the one-time box. It stays silent and does not take the focus
  (the owner's rules for checks).
- **live:** `run-check.ps1 -Record x264|amd` records during the measuring period. It prints `record:` with the file, its
  frames and its size. The `pace:` and delay lines are judged as without recording. With `--sync-test`, the file's flash
  and beep are compared too.
- NVENC and QSV can't be tried on this PC; they are covered by the mapping test only.
- **Owner step:** record a minute of a game with AMD and with x264, play both back, and listen for sync.

## Built
Plan 27 built this on the branch `plan-27-recording`. The deviations from the text above:
- The five encoder plugins load at start-up. Task 2 measured the cost the way decision 8 asks, with five starts each way
  (`record` check, section "start-up time"): the median is 137 ms without the encoder plugins and 364 ms with them, so +227 ms,
  under the 300 ms line. A later run read 119 and 325 ms (+206 ms). Lazy loading was not built.
- The sound follows libobs's own timing rule (the paragraph "The sound" above), because a card's sound is on a source clock.
- AMD H.264 records without B-frames when the frame rate divisor is above 1 (the paragraph "The recorder" above).
- The live check does not compare the file's flash and beep (the Checks list above said it would). `--sync-test` runs its
  sync tests during the recording and the owner compares the file by eye and ear; the check judges the file's frame count.

The record check (`record` ctest entry, limit 120 s, about 56 s) records into its own temporary folder and judges:
- x264 to MKV, Hybrid MP4 and MP4: one H.264 stream of 640x360 with 150 frames of 5 s at 30 fps (149, 148 and 149 seen, limit
  plus or minus 6) and one AAC stream; Indistinguishable, Lossless (UT Video and PCM, 57 to 58 of 60 frames) and Advanced files.
- AMD H.264 with 90 frames in 3 s (90 seen) and with an Advanced `bf` of 3 (the B-frames are turned off; 90 seen).
- AMD AV1 is printed, not judged: 640x362 for a 640x360 canvas (AMD pads the height).
- The canvas while recording (120/1 fps NV12 at 30 fps) and after stopping (120/1 BGRA).
- A source clock's sound: all 90 packets lined up with the video, none dropped; each packet's lead over the clock 4.1 to 7.2 ms
  against a bound of 58.3 ms.
- The stops: a new picture size, "the picture size changed"; a new source, "the capture source changed"; no second end.
- Refusals: a folder that does not exist gives libobs's reason and leaves the live canvas.
- With the volume at 0 and muted the AAC stream is still there (the level is not judged: the pattern is silent).

The other checks: the self-test's recording section (all three renderers) shows 90 frames handed off and 90 presented in 3 s
with and without a recording, the same picture, the recording started in 14 ms and stopped in 867 ms, section time 7.0 s of
15 s allowed. The `ui` check's recording section (menu, key, REC field, notice, dialog, stops) takes 7.8 s of 20 s allowed.
The live check's `--record` was written but never run; the controller's live runs (listed in HANDOFF) do that.

Not reached by any check: Exit during a recording; the engine stopping a recording for `setCapture`, `clearCapture` or `Engine::stop`; the sound moving
to a new source during a recording; libobs's own failed stop and its box; a non-zero sync offset; a stop by a profile restart.
