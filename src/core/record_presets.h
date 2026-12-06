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

// True when the encoder's B-frames must be off (its setting bf 0, in Simple and Advanced alike): AMD's H.264 encoder with a frame
// rate divisor above 1. OBS 33.0.1's obs-ffmpeg/texture-amf.cpp shifts a packet's decode time by a fixed number of timestamp
// units (its dts_offset, the B-frames plus 1), assuming one unit per frame; with a divisor libobs advances the timestamp by the
// divisor per frame, so the B-frames get a decode time after their display time and the muxer drops them (plan 27, task 3:
// 31 of 91 frames in a 3 s MKV at divisor 4). AMD's HEVC encoder uses no B-frames by default and its AV1 encoder no such shift.
bool RecordNeedsNoBFrames(RecordEncoder encoder, uint32_t divisor);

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
