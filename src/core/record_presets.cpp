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

bool RecordNeedsNoBFrames(RecordEncoder encoder, uint32_t divisor)
{
	return encoder == RecordEncoder::Amd && divisor > 1;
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
