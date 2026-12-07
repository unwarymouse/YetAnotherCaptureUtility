// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26; engine_check_deinterlace.h).
#include "engine_check_deinterlace.h"
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>
#include "core/deinterlace.h"
#include "core/frame_message.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "engine_check_common.h"
#include "engine_check_reshade.h"
#include "reshade/reshade_filter.h"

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

// The interlaced pattern at 640x360 and `fps` (30 unless given) on a 640x360 canvas, with `mode` and `order` and its clock at
// `clock_percent` of the real time (TestPatternMotion::clock_percent), settled for 300 ms.
void Start(yavcu::Engine &engine, yavcu::FrameTap &tap, DeinterlaceMode mode, FieldOrder order, bool with_audio = false,
	   uint32_t fps = 30, uint32_t clock_percent = 100)
{
	engine.setDeinterlace(mode, order);
	yavcu::TestPatternMotion motion;
	motion.interlaced = true;
	motion.clock_percent = clock_percent;
	engine.setTestPattern(640, 360, fps, with_audio, motion);
	engine.setCanvasSize(640, 360);
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	WaitFor([&] { Drain(tap); return false; }, 300);
}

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

	// The previous picture libobs pairs a frame with is no pickup (TapFilterVideo). libobs's unbuffered branch
	// (ready_deinterlace_frames in obs-source-deinterlace.c) pairs the two frames queued at a frame of the canvas only when the
	// newer one is due by the source's clock; at a steady rate on the real time it is not ("don't skip ahead": the older one is
	// shown and the newer one waits), so a 30 fps pattern, or even a 240 fps one, gives no pair (measured: no previous picture in
	// 1 s at 240 fps). The pattern at 240 fps on the 120 Hz canvas with its clock at 90 % of the real time queues two frames at
	// nearly every frame of the canvas and has them paired (measured: 120 previous pictures in 1 s). Counted as a pickup, the
	// previous picture would be superseded by its pair's newer frame in the same tick and counted as cancelled (measured with the
	// skip taken out: 120).
	{
		Start(engine, tap, DeinterlaceMode::Yadif, FieldOrder::Top, false, 240, 90);
		const uint64_t fields_before = tap.secondFieldsForCheck();
		const uint64_t previous_before = tap.previousPicturesForCheck();
		const uint64_t taken_before = tap.takenForCheck();
		const Run run = Consume(tap, 1000);
		const uint64_t fields = tap.secondFieldsForCheck() - fields_before;
		const uint64_t previous = tap.previousPicturesForCheck() - previous_before;
		const uint64_t taken = tap.takenForCheck() - taken_before;
		std::printf("Yadif at 240 fps, the pattern's clock at 90 %%: %zu frames in 1 s, %llu taken, %llu previous pictures, %llu "
			    "upstream gaps, %llu second fields, %llu skipped, %llu cancelled\n",
			    run.messages.size(), (unsigned long long)taken, (unsigned long long)previous, (unsigned long long)run.gaps,
			    (unsigned long long)fields, (unsigned long long)run.skipped, (unsigned long long)run.cancelled);
		// How many frames libobs pairs depends on the machine's timing (measured once: 8 instead of about 120 on a busy PC), so
		// the count is printed only; the check is that no previous picture is miscounted.
		if (previous < 60)
			std::printf("  (only %llu previous pictures this run: the pairing was barely exercised)\n",
				    (unsigned long long)previous);
		Check(run.cancelled == 0 && fields == 0,
		      "Yadif at 240 fps with the pattern's clock at 90 %: no previous picture libobs pairs is counted as a pickup (nothing "
		      "cancelled) or as a second field");
	}
	engine.setDeinterlace(DeinterlaceMode::Off, FieldOrder::Top);
	std::printf("deinterlacing, one field: %lu ms\n", GetTickCount() - section_start);
}

void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap, const std::string &temp)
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
		// The moment each second field is taken (bug sweep 5's D6). A second field's capture time is the one the tap writes itself
		// (its frame's time plus half the interval), so the steps above come out at 16.7 ms whenever both pictures go out; when the
		// field is taken is judged on the pickups. libobs shows a frame's second field from the canvas frame at or after the frame's
		// selection plus half its interval less 1 ms (kFrame2ToleranceNs): at 30 fps on the 120 Hz canvas the second canvas frame
		// after the frame's own, 16.7 ms after the frame's pickup. A field taken a canvas frame early (8.3 ms) or one late (25 ms,
		// as one that goes out with the next frame) falls outside 12.5 to 20.8 ms (one and a half to two and a half canvas frames).
		std::vector<uint64_t> field_gaps;
		size_t fields_on_time = 0;
		for (size_t i = 1; i < run.messages.size(); ++i) {
			const yavcu::FrameMessage &frame = run.messages[i - 1], &field = run.messages[i];
			if (!field.second_field || frame.second_field)
				continue;
			const uint64_t gap = field.pickup_ns > frame.pickup_ns ? field.pickup_ns - frame.pickup_ns : 0;
			field_gaps.push_back(gap);
			if (gap >= 12'500'000ull && gap <= 20'833'333ull)
				++fields_on_time;
		}
		std::vector<uint64_t> sorted_gaps = field_gaps;
		std::sort(sorted_gaps.begin(), sorted_gaps.end());
		const double gap_min = sorted_gaps.empty() ? -1.0 : (double)sorted_gaps.front() / 1e6;
		const double gap_median = sorted_gaps.empty() ? -1.0 : (double)sorted_gaps[sorted_gaps.size() / 2] / 1e6;
		const double gap_max = sorted_gaps.empty() ? -1.0 : (double)sorted_gaps.back() / 1e6;
		std::printf("%s: %zu pictures in 1.5 s, %llu second fields, %zu of %zu steps half a frame interval, %llu skipped, %llu "
			    "cancelled; %zu second fields right after their frame, %zu of them taken 12.5 to 20.8 ms after it (min %.1f, "
			    "median %.1f, max %.1f ms)\n",
			    yavcu::DeinterlaceModeName(m), run.messages.size(), (unsigned long long)fields, half_steps, steps,
			    (unsigned long long)run.skipped, (unsigned long long)run.cancelled, field_gaps.size(), fields_on_time, gap_min,
			    gap_median, gap_max);
		Check(run.messages.size() >= 81 && run.messages.size() <= 95 && fields >= 36 && steps > 0 && half_steps * 10 >= steps * 9 &&
			      run.skipped == 0 && run.cancelled == 0,
		      (std::string(yavcu::DeinterlaceModeName(m)) +
		       ": about two pictures per source frame (81 to 95 in 1.5 s at 30 fps, at least 36 second fields), at least 90 % of the "
		       "steps half a frame interval apart (16.7 ms within 2 ms), nothing skipped or cancelled")
			      .c_str());
		Check(field_gaps.size() >= 36 && fields_on_time * 10 >= field_gaps.size() * 9,
		      (std::string(yavcu::DeinterlaceModeName(m)) +
		       ": at least 36 second fields go out right after their frame, and at least 90 % of them are taken when libobs shows "
		       "them, two canvas frames after the frame (12.5 to 20.8 ms after its pickup)")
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

		// An animated video filter (the final review, owner's decision 2026-12-02) makes the canvas differ at every frame of the
		// canvas. The program's own test effect YavcuFrameCount.fx (tests/reshade, copied to <temp>) passes the picture through
		// and colours a 16 by 16 block in the top-left corner, away from row 270, by the frame count. The second field is looked
		// for only from the moment libobs shows it, so the bar must still move forward at nearly every step: the first field with
		// the block changed is not handed on as the second.
		const std::string work = temp + "yavcu-engine-check-deinterlace-filter";
		const std::filesystem::path work_path(std::u8string(work.begin(), work.end()));
		std::error_code ec;
		std::filesystem::remove_all(work_path, ec);
		const bool copied = CopyTestShaders(work);
		Start(engine, tap, DeinterlaceMode::Retro, FieldOrder::Top);
		const uint64_t id = engine.addFilter(yavcu::FilterKind::Video, yavcu::kReshadeFilterId);
		std::string status;
		const bool compiled =
			id &&
			engine.changeFilterSettings(id, "{\"shaders_folder\": \"" + JsonText(work + "\\Shaders") +
								"\", \"effect\": \"YavcuFrameCount.fx\"}") &&
			WaitFor([&] {
				Drain(tap);
				status = yavcu::ReshadeFilterStatus(engine.filterSource(id));
				return status == "Compiled: YavcuFrameCount, 1 pass";
			}, 10000);
		WaitFor([&] { Drain(tap); return false; }, 300);
		const uint64_t fields_before = tap.secondFieldsForCheck();
		const std::vector<int> animated = ConsumeBars(tap, reader, 1500, nullptr);
		const uint64_t fields = tap.secondFieldsForCheck() - fields_before;
		CountSteps(animated, &forward, &back);
		std::printf("Retro, top field first, with an animated filter (%s): %zu pictures, %llu second fields, %d steps forward, %d "
			    "back\n",
			    status.c_str(), animated.size(), (unsigned long long)fields, forward, back);
		Check(copied && compiled && forward >= 60 && back <= forward / 20 && fields >= 36,
		      "Retro with the top field first and an animated video filter (YavcuFrameCount.fx): the bar moves forward at nearly "
		      "every step (at least 60 forward, back at most 5 %) and at least 36 second fields go out in 1.5 s");

		// The same at 25 fps, as a 576i device sends it (bug sweep 5, the frame tap review's follow-up 5): libobs shows the second
		// field 19 ms after the frame's selection, at the third canvas frame after it (25 ms), and the next frame comes 40 ms after
		// it. The filter stays for the new source. 25 fps for 1.5 s is about 37 frames: at least 50 steps forward and 30 second
		// fields (the 30 fps line's 60 and 36, times 25 / 30).
		Start(engine, tap, DeinterlaceMode::Retro, FieldOrder::Top, false, 25);
		std::string status_25;
		const bool compiled_25 = id && WaitFor([&] {
			Drain(tap);
			status_25 = yavcu::ReshadeFilterStatus(engine.filterSource(id));
			return status_25 == "Compiled: YavcuFrameCount, 1 pass";
		}, 10000);
		const uint64_t fields_before_25 = tap.secondFieldsForCheck();
		const std::vector<int> animated_25 = ConsumeBars(tap, reader, 1500, nullptr);
		const uint64_t fields_25 = tap.secondFieldsForCheck() - fields_before_25;
		CountSteps(animated_25, &forward, &back);
		std::printf("Retro at 25 fps, top field first, with an animated filter (%s): %zu pictures, %llu second fields, %d steps "
			    "forward, %d back\n",
			    status_25.c_str(), animated_25.size(), (unsigned long long)fields_25, forward, back);
		Check(copied && compiled && compiled_25 && forward >= 50 && back <= forward / 20 && fields_25 >= 30,
		      "Retro at 25 fps (576i) with the top field first and an animated video filter (YavcuFrameCount.fx): the bar moves "
		      "forward at nearly every step (at least 50 forward, back at most 5 %) and at least 30 second fields go out in 1.5 s");
		if (id)
			engine.removeFilter(id);
		std::filesystem::remove_all(work_path, ec);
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
