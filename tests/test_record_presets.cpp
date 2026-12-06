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

TEST(record_amd_h264_b_frames_off_with_a_divisor)
{
	CHECK(RecordNeedsNoBFrames(RecordEncoder::Amd, 2));
	CHECK(RecordNeedsNoBFrames(RecordEncoder::Amd, 5));
	CHECK(!RecordNeedsNoBFrames(RecordEncoder::Amd, 1));
	CHECK(!RecordNeedsNoBFrames(RecordEncoder::AmdHevc, 2));
	CHECK(!RecordNeedsNoBFrames(RecordEncoder::AmdAv1, 2));
	CHECK(!RecordNeedsNoBFrames(RecordEncoder::X264, 4));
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
	CHECK_EQ(kRecordAudioBitrate, 192); // OBS 33's Simple mode recording (SimpleOutput.cpp)
}
