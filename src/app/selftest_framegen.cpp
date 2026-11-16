// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_framegen.h"
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "app/selftest_common.h"
#include "core/adaptive.h"
#include "engine/engine.h"
#include "core/clock.h"
#include "output/frame_generator.h"
#include "output/output_stage.h"
#include "output/repeat_detector.h"
#include "output/amf_frc.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

using namespace selftest;

constexpr uint32_t kW = 1920;
constexpr uint32_t kH = 1080;
// The bar: the test pattern's colours, a white bar 64 pixels wide over rows 500 to 899, at x 603 in A and 627 in B (24
// pixels per pair, not on a block edge).
constexpr int kBarX = 603;
constexpr int kBarW = 64;
constexpr int kBarTop = 500;
constexpr int kBarBottom = 900;
constexpr int kBarStep = 24;
constexpr uint32_t kBarRow = 700; // a row through the bar
// The pan: a patterned background that moves 24 pixels right and 12 down per pair. Its frames are parts of one larger
// canvas: the frame at shift (sx, sy) starts at (32 - sx, 16 - sy) of it.
constexpr int kPanX = 24;
constexpr int kPanY = 12;
constexpr uint32_t kCanvasW = kW + 64;
constexpr uint32_t kCanvasH = kH + 32;
// The still box on the pan: 240 by 160 pixels at (840, 460), a pattern of its own, in the same place in A and B.
constexpr int kBoxX = 840;
constexpr int kBoxY = 460;
constexpr int kBoxW = 240;
constexpr int kBoxH = 160;

uint32_t Hash(int x, int y, uint32_t seed)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}

// Value noise: random values at whole positions, joined smoothly; 0 to 1.
double ValueNoise(double x, double y, uint32_t seed)
{
	const double fx = std::floor(x);
	const double fy = std::floor(y);
	const int xi = (int)fx;
	const int yi = (int)fy;
	double u = x - fx;
	double v = y - fy;
	u = u * u * (3.0 - 2.0 * u);
	v = v * v * (3.0 - 2.0 * v);
	auto at = [&](int dx, int dy) { return (double)(Hash(xi + dx, yi + dy, seed) & 0xffffu) / 65535.0; };
	const double top = at(0, 0) + (at(1, 0) - at(0, 0)) * u;
	const double bottom = at(0, 1) + (at(1, 1) - at(0, 1)) * u;
	return top + (bottom - top) * v;
}

// A pattern with detail at 64, 16 and 4 pixels, so that every level of the generator's pyramid has something to match; 0 to 1.
double Pattern(double x, double y, uint32_t seed)
{
	return 0.5 * ValueNoise(x / 64.0, y / 64.0, seed) + 0.3 * ValueNoise(x / 16.0, y / 16.0, seed + 1) +
	       0.2 * ValueNoise(x / 4.0, y / 4.0, seed + 2);
}

// A picture of the pattern, w x h, 8-bit B, G, R, A; each colour from its own seeds, base to base + range.
std::vector<uint8_t> PatternCanvas(uint32_t w, uint32_t h, uint32_t seed, double base, double range)
{
	std::vector<uint8_t> out((size_t)w * h * 4);
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x) {
			uint8_t *p = &out[((size_t)y * w + x) * 4];
			for (uint32_t c = 0; c < 3; ++c)
				p[c] = (uint8_t)std::lround(base + range * Pattern((double)x, (double)y, seed + 10u * c));
			p[3] = 255;
		}
	return out;
}

// The kW x kH part of a canvas kCanvasW pixels wide whose top left corner is (x0, y0).
std::vector<uint8_t> CropCanvas(const std::vector<uint8_t> &canvas, uint32_t x0, uint32_t y0)
{
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		std::memcpy(&out[(size_t)y * kW * 4], &canvas[((size_t)(y + y0) * kCanvasW + x0) * 4], (size_t)kW * 4);
	return out;
}

// The pan's frame at the shift (sx, sy) from A.
std::vector<uint8_t> PanFrame(const std::vector<uint8_t> &canvas, int sx, int sy)
{
	return CropCanvas(canvas, (uint32_t)(32 - sx), (uint32_t)(16 - sy));
}

// The still box drawn over a frame.
void PutBox(std::vector<uint8_t> *frame, const std::vector<uint8_t> &box)
{
	for (int y = 0; y < kBoxH; ++y)
		std::memcpy(&(*frame)[((size_t)(kBoxY + y) * kW + kBoxX) * 4], &box[(size_t)y * kBoxW * 4], (size_t)kBoxW * 4);
}

// The bar's frame with the bar at x.
std::vector<uint8_t> BarFrame(int x)
{
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t px = 0; px < kW; ++px) {
			const bool white = (int)y >= kBarTop && (int)y < kBarBottom && (int)px >= x && (int)px < x + kBarW;
			uint8_t *p = &out[((size_t)y * kW + px) * 4];
			p[0] = white ? 255 : 64;
			p[1] = white ? 255 : 128;
			p[2] = white ? 255 : 192;
			p[3] = 255;
		}
	return out;
}

// A small moving object on a still background: a white square of `size` pixels at (x, y) in A, moving (kSmallStep, 0) per
// pair. A 3 by 3 vector median could erase the vector of an object of 2 by 2 blocks or fewer, so the bench has one of 16
// pixels (on the block grid) and one of 24 pixels (offset by 4 pixels from it; 2 by 2 blocks lie wholly inside it too).
struct SmallObject {
	int x;
	int y;
	int size;
};
constexpr int kSmallStep = 24;
constexpr SmallObject kSmallObjects[2] = {{600, 496, 16}, {604, 500, 24}};

// The object drawn white over a frame, `shift` pixels to the right of its place in A.
void PutObject(std::vector<uint8_t> *frame, const SmallObject &o, int shift)
{
	for (int y = o.y; y < o.y + o.size; ++y)
		std::memset(&(*frame)[((size_t)y * kW + (size_t)(o.x + shift)) * 4], 255, (size_t)o.size * 4);
}

struct BenchFrame {
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> srv;
};

// The bench: a device of its own (multithread protected, so AMD's generator can work on it in Task 4), the generator on it
// started and sized for 1920x1080, and the graphics card's time of any work.
class GenBench {
public:
	bool init(std::string *error)
	{
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
					     D3D11_SDK_VERSION, &device_, nullptr, &context_))) {
			*error = "D3D11CreateDevice failed";
			return false;
		}
		ComPtr<ID3D10Multithread> multithread;
		if (SUCCEEDED(device_.As(&multithread)))
			multithread->SetMultithreadProtected(TRUE);
		const ULONGLONG start = GetTickCount64();
		generator_.start(device_.Get(), context_.Get());
		while (!generator_.shadersReady() && generator_.error().empty() && GetTickCount64() - start < 10000)
			Sleep(5);
		compile_ms_ = GetTickCount64() - start;
		if (!generator_.shadersReady()) {
			*error = generator_.error().empty() ? std::string("the frame generator's shaders were not ready within 10 s")
							    : generator_.error();
			return false;
		}
		return generator_.resize(kW, kH, error);
	}

	// A still frame as a texture the generator (and AMD's generator) can read; w x h pixels.
	bool upload(const std::vector<uint8_t> &bgra, BenchFrame *frame, uint32_t w = kW, uint32_t h = kH)
	{
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = w;
		td.Height = h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the presenter's frame generation inputs
		const D3D11_SUBRESOURCE_DATA data = {bgra.data(), w * 4, 0};
		return SUCCEEDED(device_->CreateTexture2D(&td, &data, &frame->texture)) &&
		       SUCCEEDED(device_->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
	}

	// The graphics card's time of `runs` runs of `work`, in ms each: one run untimed first (the card busy, its clocks up),
	// then the runs issued back to back, each inside a disjoint query of its own with a timestamp before and after it, read
	// once after a flush. Nothing waits between the runs, so the card does not idle and drop its clocks between them. A run
	// during which the card's clock changed (its disjoint query says so) is left out; the times of the others, at least
	// `least` of them. Empty when fewer could be read.
	std::vector<double> timedSet(const std::function<void()> &work, int runs, int least)
	{
		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		std::vector<ComPtr<ID3D11Query>> disjoints((size_t)runs);
		bool made = true;
		for (ComPtr<ID3D11Query> &q : disjoints)
			made = made && SUCCEEDED(device_->CreateQuery(&qd, &q));
		std::vector<ComPtr<ID3D11Query>> stamps((size_t)runs * 2);
		qd.Query = D3D11_QUERY_TIMESTAMP;
		for (ComPtr<ID3D11Query> &q : stamps)
			made = made && SUCCEEDED(device_->CreateQuery(&qd, &q));
		if (!made)
			return {};
		work();
		for (size_t i = 0; i < (size_t)runs; ++i) {
			context_->Begin(disjoints[i].Get());
			context_->End(stamps[2 * i].Get());
			work();
			context_->End(stamps[2 * i + 1].Get());
			context_->End(disjoints[i].Get());
		}
		context_->Flush();
		// Waits for a query's result (at most about 4 seconds); false when it did not come back.
		auto wait = [&](ID3D11Query *query, void *data, UINT size) {
			HRESULT hr = S_FALSE;
			for (int i = 0; i < 4000 && (hr = context_->GetData(query, data, size, 0)) == S_FALSE; ++i)
				Sleep(1);
			return hr == S_OK;
		};
		std::vector<double> ms;
		for (size_t i = 0; i < (size_t)runs; ++i) {
			D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
			UINT64 t0 = 0, t1 = 0;
			if (!wait(disjoints[i].Get(), &dj, sizeof(dj)) || dj.Disjoint || dj.Frequency == 0 ||
			    !wait(stamps[2 * i].Get(), &t0, sizeof(t0)) || !wait(stamps[2 * i + 1].Get(), &t1, sizeof(t1)) || t1 < t0)
				continue;
			ms.push_back((double)(t1 - t0) * 1000.0 / (double)dj.Frequency);
		}
		if (ms.size() < (size_t)least)
			return {};
		return ms;
	}

	// The time of `work` in ms over 7 runs (timedSet; a run during which the card's clock changed is left out, at least 5
	// must be left): the least, the median and the most, and how many runs. When the least is above `limit`, 7 more runs are
	// measured and the figures are of all of them. All -1 when the times could not be read. The
	// lines judge the least: the generator's work is fixed and every run does the same work on the same data, so its least
	// time is its own cost, and other work on the card (other programs, the self-test's own output stage) only makes a run
	// slower. The live check judges the real time under real load.
	struct Timing {
		double min = -1.0;
		double median = -1.0;
		double max = -1.0;
		size_t runs = 0;
	};
	static constexpr int kTimedRuns = 7;
	static constexpr int kLeastTimedRuns = 5;
	Timing timedRuns(const std::function<void()> &work, double limit)
	{
		std::vector<double> ms = timedSet(work, kTimedRuns, kLeastTimedRuns);
		if (ms.empty())
			return Timing{};
		if (*std::min_element(ms.begin(), ms.end()) > limit) {
			const std::vector<double> more = timedSet(work, kTimedRuns, kLeastTimedRuns);
			ms.insert(ms.end(), more.begin(), more.end());
		}
		std::sort(ms.begin(), ms.end());
		return Timing{ms.front(), ms[ms.size() / 2], ms.back(), ms.size()};
	}

	FrameGenerator &generator() { return generator_; }
	ID3D11Device *device() const { return device_.Get(); }
	ID3D11DeviceContext *context() const { return context_.Get(); }
	uint64_t compileMs() const { return compile_ms_; }

private:
	ComPtr<ID3D11Device> device_;
	ComPtr<ID3D11DeviceContext> context_;
	FrameGenerator generator_; // declared after the device: released before it
	uint64_t compile_ms_ = 0;
};

// The bench's pictures: the bar, the pan, the still box on the pan, and the B of a scene cut (a different, dark pattern); the
// canvas of the low-contrast scenes (levels 16 to 40).
struct Scenes {
	std::vector<uint8_t> pan_canvas;
	std::vector<uint8_t> dim_canvas;
	std::vector<uint8_t> box;
	BenchFrame bar_a, bar_b, pan_a, pan_b, box_a, box_b, cut_b;
	BenchFrame small_a[2], small_b[2]; // the small objects (kSmallObjects) on a still textured background
};

bool MakeScenes(GenBench &bench, Scenes *s)
{
	s->pan_canvas = PatternCanvas(kCanvasW, kCanvasH, 1, 40.0, 175.0);
	s->dim_canvas = PatternCanvas(kCanvasW, kCanvasH, 401, 16.0, 24.0);
	s->box = PatternCanvas((uint32_t)kBoxW, (uint32_t)kBoxH, 77, 30.0, 200.0);
	std::vector<uint8_t> box_a = PanFrame(s->pan_canvas, 0, 0);
	std::vector<uint8_t> box_b = PanFrame(s->pan_canvas, kPanX, kPanY);
	PutBox(&box_a, s->box);
	PutBox(&box_b, s->box);
	const std::vector<uint8_t> dark = PatternCanvas(kCanvasW, kCanvasH, 101, 10.0, 50.0);
	// The small objects' background: textured and still, but below the level of the white objects' edges (green 40 to 160).
	const std::vector<uint8_t> still = PanFrame(PatternCanvas(kCanvasW, kCanvasH, 301, 40.0, 120.0), 0, 0);
	for (int i = 0; i < 2; ++i) {
		std::vector<uint8_t> a = still, b = still;
		PutObject(&a, kSmallObjects[i], 0);
		PutObject(&b, kSmallObjects[i], kSmallStep);
		if (!bench.upload(a, &s->small_a[i]) || !bench.upload(b, &s->small_b[i]))
			return false;
	}
	return bench.upload(BarFrame(kBarX), &s->bar_a) && bench.upload(BarFrame(kBarX + kBarStep), &s->bar_b) &&
	       bench.upload(PanFrame(s->pan_canvas, 0, 0), &s->pan_a) &&
	       bench.upload(PanFrame(s->pan_canvas, kPanX, kPanY), &s->pan_b) && bench.upload(box_a, &s->box_a) &&
	       bench.upload(box_b, &s->box_b) && bench.upload(PanFrame(dark, 0, 0), &s->cut_b);
}

// A 4-byte texture read back row by row (no padding), in its own byte order.
bool ReadTexture(ID3D11Device *device, ID3D11DeviceContext *context, ID3D11Texture2D *texture, std::vector<uint8_t> *pixels,
		 uint32_t *width, uint32_t *height)
{
	if (!texture)
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	texture->GetDesc(&td);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.BindFlags = 0;
	td.MiscFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const size_t row = (size_t)td.Width * 4;
	pixels->resize(row * td.Height);
	for (UINT y = 0; y < td.Height; ++y)
		std::memcpy(pixels->data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y, row);
	context->Unmap(staging.Get(), 0);
	*width = td.Width;
	*height = td.Height;
	return true;
}

// The generator's last made frame as B, G, R, A (it is written as R, G, B, A).
bool ReadOutput(GenBench &bench, std::vector<uint8_t> *bgra)
{
	uint32_t w = 0, h = 0;
	if (!ReadTexture(bench.device(), bench.context(), bench.generator().outputTexture(), bgra, &w, &h) || w != kW || h != kH)
		return false;
	for (size_t i = 0; i < bgra->size(); i += 4)
		std::swap((*bgra)[i], (*bgra)[i + 2]);
	return true;
}

// The bar's two edges in row kBarRow of a kW-wide B, G, R, A picture (green rising and falling through kBarLevel).
void BarEdges(const std::vector<uint8_t> &bgra, double *left, double *right)
{
	const uint8_t *row = &bgra[(size_t)kBarRow * kW * 4];
	*left = RisingEdge(row, kW, 1, kBarLevel);
	*right = FallingEdge(row, kW, 1, kBarLevel, *left);
}

// Pixels of row kBarRow that are neither the background nor the bar (green 140 to 245), more than 2 pixels from both
// edges: a ghost or a smear. Printed, not judged.
int MixedPixels(const std::vector<uint8_t> &bgra, double left, double right)
{
	int mixed = 0;
	for (uint32_t x = 0; x < kW; ++x) {
		const int g = bgra[((size_t)kBarRow * kW + x) * 4 + 1];
		const double centre = (double)x + 0.5;
		if (g >= 140 && g <= 245 && std::fabs(centre - left) > 2.0 && std::fabs(centre - right) > 2.0)
			++mixed;
	}
	return mixed;
}

// The mean (over blue, green and red) and the largest absolute difference between two kW x kH pictures inside [x0, x1) x
// [y0, y1), leaving out the rectangle `skip` (x, y, x end, y end; all 0: none).
void Difference(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, int x0, int x1, int y0, int y1, const int skip[4],
		double *mean, int *largest)
{
	double sum = 0.0;
	size_t count = 0;
	*largest = 0;
	for (int y = y0; y < y1; ++y)
		for (int x = x0; x < x1; ++x) {
			if (x >= skip[0] && x < skip[2] && y >= skip[1] && y < skip[3])
				continue;
			const size_t i = ((size_t)y * kW + (size_t)x) * 4;
			for (int c = 0; c < 3; ++c) {
				const int d = std::abs((int)a[i + (size_t)c] - (int)b[i + (size_t)c]);
				sum += d;
				*largest = std::max(*largest, d);
			}
			++count;
		}
	*mean = count ? sum / (3.0 * (double)count) : 256.0;
}

// How many pixels of two B, G, R, A pictures of the same size differ in blue, green or red.
size_t DifferingPixels(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b)
{
	size_t differing = 0;
	for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
		differing += (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ? 1 : 0;
	return differing;
}

// The scene-cut rule's figures of the generator's last pair as text.
std::string CutText(const FrameGenerator::CheckFigures &f)
{
	char text[360];
	std::snprintf(text, sizeof(text), "the smallest level's blocks that match badly, forward %u of %u and backward %u of %u "
		      "(%s); at the frame's size forward %u and backward %u (the pair's noise cost %u)", f.cut_poor[0], f.cut_blocks[0],
		      f.cut_poor[1], f.cut_blocks[1], f.cut ? "a scene cut" : "not a scene cut", f.poor[0], f.poor[1], f.noise);
	return text;
}

// The pair's noise cost of the generator's last pair as text.
std::string NoiseText(FrameGenerator &gen)
{
	FrameGenerator::CheckFigures f;
	return gen.readCheckFigures(&f) ? "the pair's noise cost " + std::to_string(f.noise) : std::string("the noise cost not read");
}

// The frames at t of the design's checks: the bar at t = 1/3, 1/2 and 3/4 within 1 pixel, the pan as a whole, the still box
// in its place, a scene cut without a blend; then the time of a motion field and one frame at 1920x1080.
void CheckFramesAtT(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	const int no_skip[4] = {0, 0, 0, 0};
	std::vector<uint8_t> out;
	char line[480];
	char what[200];
	// The bar. Its pair's motion field is computed once (key 1) and reused for the three moments.
	for (const double t : moments) {
		const bool made = gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 1, (float)t) && ReadOutput(bench, &out);
		double left = -1.0, right = -1.0;
		if (made)
			BarEdges(out, &left, &right);
		const double want_left = kBarX + kBarStep * t;
		const double want_right = want_left + kBarW;
		std::snprintf(line, sizeof(line), "generator bench, the bar at t = %.3f: edges at %.2f and %.2f, its place %.2f and %.2f; "
			      "%d mixed pixels in the row away from the edges", t, left, right, want_left, want_right,
			      made ? MixedPixels(out, left, right) : -1);
		Line(line);
		std::snprintf(what, sizeof(what), "the moving bar is at its place at t = %.3f, within 1 pixel at both edges", t);
		Check(made && std::fabs(left - want_left) <= 1.0 && std::fabs(right - want_right) <= 1.0, what);
	}
	// The pan: the frame at t is the background moved by t of its motion (24 t right, 12 t down: whole pixels at these t).
	for (const double t : moments) {
		const int sx = (int)std::lround(kPanX * t);
		const int sy = (int)std::lround(kPanY * t);
		const bool made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 3, (float)t) && ReadOutput(bench, &out);
		double mean = 256.0;
		int largest = 256;
		if (made)
			Difference(out, PanFrame(s.pan_canvas, sx, sy), 64, (int)kW - 64, 64, (int)kH - 64, no_skip, &mean, &largest);
		std::snprintf(line, sizeof(line), "generator bench, the pan at t = %.3f against the background moved by (%d, %d), away "
			      "from the edges: mean difference %.3f, largest %d of 255", t, sx, sy, mean, largest);
		Line(line);
		std::snprintf(what, sizeof(what), "the panning background moves as a whole at t = %.3f (a mean difference of at most 1 "
			      "of 255 from the background moved by t)", t);
		Check(made && mean <= 1.0, what);
	}
	// The still box on the pan: inside the box (8 pixels in from its edges) the box as it is; the background 48 pixels or more
	// away from it moves as a whole.
	const int around_box[4] = {kBoxX - 48, kBoxY - 48, kBoxX + kBoxW + 48, kBoxY + kBoxH + 48};
	for (const double t : moments) {
		const int sx = (int)std::lround(kPanX * t);
		const int sy = (int)std::lround(kPanY * t);
		std::vector<uint8_t> reference = PanFrame(s.pan_canvas, sx, sy);
		PutBox(&reference, s.box);
		const bool made = gen.makeFrame(s.box_a.srv.Get(), s.box_b.srv.Get(), 4, (float)t) && ReadOutput(bench, &out);
		double box_mean = 256.0, pan_mean = 256.0;
		int box_largest = 256, pan_largest = 256;
		if (made) {
			Difference(out, reference, kBoxX + 8, kBoxX + kBoxW - 8, kBoxY + 8, kBoxY + kBoxH - 8, no_skip, &box_mean, &box_largest);
			Difference(out, reference, 64, (int)kW - 64, 64, (int)kH - 64, around_box, &pan_mean, &pan_largest);
		}
		std::snprintf(line, sizeof(line), "generator bench, the still box at t = %.3f: inside it mean %.3f, largest %d of 255; "
			      "the background around it mean %.3f, largest %d", t, box_mean, box_largest, pan_mean, pan_largest);
		Line(line);
		std::snprintf(what, sizeof(what), "the still box stays where it is at t = %.3f (inside it every pixel within 2 of 255)", t);
		Check(made && box_largest <= 2, what);
		std::snprintf(what, sizeof(what), "around the still box the background moves as a whole at t = %.3f (mean at most 1)", t);
		Check(made && pan_mean <= 1.0, what);
	}
	// A scene cut: B is another, dark picture. The frame at t = 0.5 is A as it is.
	const bool cut_made = gen.makeFrame(s.pan_a.srv.Get(), s.cut_b.srv.Get(), 2, 0.5f) && ReadOutput(bench, &out);
	FrameGenerator::CheckFigures figures;
	const bool cut_read = cut_made && gen.readCheckFigures(&figures);
	const std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	const size_t differing = cut_made ? DifferingPixels(out, a) : kW * kH;
	std::snprintf(line, sizeof(line), "generator bench, a scene cut: %s; the frame at t = 0.5 differs from A in %zu pixels",
		      CutText(figures).c_str(), differing);
	Line(line);
	Check(cut_read && figures.cut && differing == 0, "a scene cut gives no blended frame: the frame at t = 0.5 is A as it is");
	// The time of the pair's two motion fields (with their check) and one frame at 1920x1080 (the pan: every block has texture).
	const GenBench::Timing ms = bench.timedRuns([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0, 0.5f); }, 4.0);
	std::snprintf(line, sizeof(line), "generator bench, both motion fields and one frame of a 1920x1080 pair: min %.3f ms "
		      "(median %.3f, max %.3f of %zu) on the graphics card (the limit is 4 ms, judged on the minimum)", ms.min, ms.median,
		      ms.max, ms.runs);
	Line(line);
	Check(ms.min >= 0.0 && ms.min <= 4.0,
	      "both motion fields and one frame of a 1920x1080 pair take at most 4 ms of graphics-card time (the least of the runs)");
}

// The same bar through AMD's generator (AmfFrc, as Always x2 uses it) at t = 0.5: both position errors printed side by side,
// not judged (the design).
void CompareWithAmd(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> ours;
	double our_left = -1.0, our_right = -1.0;
	if (gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 1, 0.5f) && ReadOutput(bench, &ours))
		BarEdges(ours, &our_left, &our_right);
	const double want_left = kBarX + kBarStep * 0.5;
	const double want_right = want_left + kBarW;
	char line[520];
	AmfFrc frc;
	std::string error;
	if (!frc.init(bench.device(), kW, kH, &error)) {
		std::snprintf(line, sizeof(line), "generator bench, the bar at t = 0.5 (its place %.2f to %.2f): the program's generator "
			      "%.2f to %.2f (errors %+.2f and %+.2f pixels); AMD's generator did not start, so it is not compared: %s",
			      want_left, want_right, our_left, our_right, our_left - want_left, our_right - want_right, error.c_str());
		Line(line);
		return;
	}
	ID3D11Texture2D *between = nullptr;
	bool ok = frc.process(s.bar_a.texture.Get(), 0, 333333, &between, &error);
	between = nullptr;
	ok = ok && frc.process(s.bar_b.texture.Get(), 333333, 333333, &between, &error);
	double amd_left = -1.0, amd_right = -1.0;
	std::vector<uint8_t> amd;
	uint32_t w = 0, h = 0;
	const bool have_amd = ok && between && ReadTexture(bench.device(), bench.context(), between, &amd, &w, &h) && w == kW && h == kH;
	if (have_amd)
		BarEdges(amd, &amd_left, &amd_right);
	frc.shutdown();
	if (!have_amd) {
		std::snprintf(line, sizeof(line), "generator bench, the bar at t = 0.5 (its place %.2f to %.2f): the program's generator "
			      "%.2f to %.2f (errors %+.2f and %+.2f pixels); AMD's frame is not compared: %s", want_left, want_right,
			      our_left, our_right, our_left - want_left, our_right - want_right,
			      !ok ? ("AMD's generator failed: " + error).c_str()
				  : (between ? "its frame could not be read back, or is not 1920x1080" : "it gave no frame between the two"));
		Line(line);
		return;
	}
	std::snprintf(line, sizeof(line), "generator bench, the bar at t = 0.5 (its place %.2f to %.2f): the program's generator "
		      "%.2f to %.2f (errors %+.2f and %+.2f pixels), AMD's generator %.2f to %.2f (errors %+.2f and %+.2f pixels)",
		      want_left, want_right, our_left, our_right, our_left - want_left, our_right - want_right, amd_left, amd_right,
		      amd_left - want_left, amd_right - want_right);
	Line(line);
}

// The occlusion scene: a patterned box of kOccW x kOccH pixels at (kOccX, kOccY) in A moves (kOccVx, kOccVy) per pair over the
// still patterned background, and is kOccBrighter levels brighter in every channel in B, so that the weight of the mix by t shows
// (over three channels that is 36 levels in sum, more than the 24 in which two samples agree: they agree only once the block's
// brightness change is taken off).
constexpr int kOccX = 800;
constexpr int kOccY = 480;
constexpr int kOccW = 160;
constexpr int kOccH = 120;
constexpr int kOccVx = 25;
constexpr int kOccVy = 10;
constexpr int kOccBrighter = 12;

// A sample of a w x h B, G, R, A picture at the position (x, y) in pixels (pixel k's centre at k + 0.5), bilinear and clamped
// at the edges, as the generator's sampler reads it; channel c (0 to 2).
double SamplePicture(const std::vector<uint8_t> &f, uint32_t w, uint32_t h, double x, double y, int c)
{
	const double u = std::min(std::max(x - 0.5, 0.0), (double)w - 1.0);
	const double v = std::min(std::max(y - 0.5, 0.0), (double)h - 1.0);
	const int x0 = (int)std::floor(u);
	const int y0 = (int)std::floor(v);
	const int x1 = std::min(x0 + 1, (int)w - 1);
	const int y1 = std::min(y0 + 1, (int)h - 1);
	const double fx = u - x0;
	const double fy = v - y0;
	auto at = [&](int px, int py) { return (double)f[((size_t)py * w + (size_t)px) * 4 + (size_t)c]; };
	const double top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
	const double bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
	return top + (bottom - top) * fy;
}

double SampleBilinear(const std::vector<uint8_t> &f, double x, double y, int c)
{
	return SamplePicture(f, kW, kH, x, y, c);
}

// A w x h frame of a canvas (cw x ch pixels) seen through a window at (ox, oy) of it, the canvas moved by (sx, sy): pixel
// (x, y) shows the canvas at (x + ox - sx, y + oy - sy) (bilinear between the canvas's pixels for a shift that is not whole,
// rounded). PanFrame is this with the window at (32, 16) and whole shifts.
std::vector<uint8_t> ShiftedFrame(const std::vector<uint8_t> &canvas, uint32_t cw, uint32_t ch, double ox, double oy, double sx,
				  double sy, uint32_t w = kW, uint32_t h = kH)
{
	std::vector<uint8_t> out((size_t)w * h * 4);
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x) {
			uint8_t *p = &out[((size_t)y * w + x) * 4];
			for (int c = 0; c < 3; ++c)
				p[c] = (uint8_t)std::lround(SamplePicture(canvas, cw, ch, x + 0.5 + ox - sx, y + 0.5 + oy - sy, c));
			p[3] = 255;
		}
	return out;
}

// A w x h pattern drawn over a frame with its top left corner at (x, y).
void PutPattern(std::vector<uint8_t> *frame, const std::vector<uint8_t> &pattern, int w, int h, int x, int y)
{
	for (int py = 0; py < h; ++py)
		std::memcpy(&(*frame)[((size_t)(y + py) * kW + (size_t)x) * 4], &pattern[(size_t)py * w * 4], (size_t)w * 4);
}

// What one region of a frame at t is judged on: the mean and the largest absolute difference over blue, green and red, and
// the pixels counted.
struct RegionFigures {
	double mean = 256.0;
	double largest = 256.0;
	size_t pixels = 0;
};

// The difference of `out` from `reference(x, y, c)` over the pixels whose centre `in(cx, cy)` accepts.
RegionFigures Region(const std::vector<uint8_t> &out, const std::function<bool(double, double)> &in,
		     const std::function<double(int, int, int)> &reference)
{
	RegionFigures r;
	double sum = 0.0;
	r.largest = 0.0;
	for (int y = 0; y < (int)kH; ++y)
		for (int x = 0; x < (int)kW; ++x) {
			if (!in((double)x + 0.5, (double)y + 0.5))
				continue;
			++r.pixels;
			for (int c = 0; c < 3; ++c) {
				const double d = std::fabs((double)out[((size_t)y * kW + (size_t)x) * 4 + (size_t)c] - reference(x, y, c));
				sum += d;
				r.largest = std::max(r.largest, d);
			}
		}
	r.mean = r.pixels ? sum / (3.0 * (double)r.pixels) : 256.0;
	return r;
}

// A box of w x h pixels (kOccW x kOccH unless said) at (x, y) in A moving (vx, vy) per pair over a background that moves
// (bg_vx, bg_vy) per pair around it; `background(cx, cy, c, t)` is the background without the box at the pixel centre (cx, cy)
// at the moment t (0: A, 1: B), from the known pictures (bilinear).
struct BoxMotion {
	double x, y;
	double vx, vy;
	double bg_vx, bg_vy;
	std::function<double(double, double, int, double)> background;
	int w = kOccW;
	int h = kOccH;
};

// The three regions of a frame at t of a box scene, each shrunk by 2 pixels at its borders (a sub-pixel edge is blended):
// inside the box at t, against the processor's own bilinear samples of A moved back by t and of B moved forward by 1 - t,
// mixed by 1 - t and t; the strip it has left (background visible at t that A's box hid: A's box moved with the background
// by t, outside the box at t and 2 pixels around it) and the strip it is covering (background visible at t that B's box will
// hide: B's box moved back with the background by 1 - t), both against the background at t.
struct BoxFigures {
	RegionFigures inside, uncovered, covered;
};

BoxFigures MeasureBox(const std::vector<uint8_t> &out, const std::vector<uint8_t> &a, const std::vector<uint8_t> &b,
		      const BoxMotion &m, double t)
{
	auto inside = [&](double cx, double cy, double x0, double y0, double margin) {
		return cx >= x0 + margin && cx <= x0 + m.w - margin && cy >= y0 + margin && cy <= y0 + m.h - margin;
	};
	const double tx = m.x + m.vx * t, ty = m.y + m.vy * t;
	const double ux = m.x + m.bg_vx * t, uy = m.y + m.bg_vy * t;
	const double cx0 = m.x + m.vx - m.bg_vx * (1.0 - t), cy0 = m.y + m.vy - m.bg_vy * (1.0 - t);
	auto away = [&](double cx, double cy) { return !inside(cx, cy, tx, ty, -2.0); };
	auto background_at_t = [&](int x, int y, int c) { return m.background(x + 0.5, y + 0.5, c, t); };
	BoxFigures f;
	f.inside = Region(out, [&](double cx, double cy) { return inside(cx, cy, tx, ty, 2.0); },
			  [&](int x, int y, int c) {
				  const double px = x + 0.5, py = y + 0.5;
				  return (1.0 - t) * SampleBilinear(a, px - t * m.vx, py - t * m.vy, c) +
					 t * SampleBilinear(b, px + (1.0 - t) * m.vx, py + (1.0 - t) * m.vy, c);
			  });
	f.uncovered = Region(out, [&](double cx, double cy) { return inside(cx, cy, ux, uy, 2.0) && away(cx, cy); }, background_at_t);
	f.covered = Region(out, [&](double cx, double cy) { return inside(cx, cy, cx0, cy0, 2.0) && away(cx, cy); }, background_at_t);
	return f;
}

// The blocks of `field` (bw blocks a row) in [bx0, bx1) x [by0, by1), leaving out those for which `skip(bx, by)` is true (an
// empty function: none): how many there are (*total) and how many have the vector (vx, vy); *other gets the first that has not.
size_t CountVector(const std::vector<MotionVector> &field, uint32_t bw, int bx0, int bx1, int by0, int by1, int vx, int vy,
		   const std::function<bool(int, int)> &skip, size_t *total, std::string *other)
{
	size_t matching = 0;
	*total = 0;
	other->clear();
	for (int by = by0; by < by1; ++by)
		for (int bx = bx0; bx < bx1; ++bx) {
			if (skip && skip(bx, by))
				continue;
			const MotionVector &v = field[(size_t)by * bw + (size_t)bx];
			++*total;
			if (v.x == vx && v.y == vy) {
				++matching;
			} else if (other->empty()) {
				char text[96];
				std::snprintf(text, sizeof(text), "; block (%d, %d) has (%d, %d)", bx, by, v.x, v.y);
				*other = text;
			}
		}
	return matching;
}

// The blocks with no true match of the scene whose fields the generator made last (printed, not judged): A's blocks that
// `covered` names (their content is hidden in B) and B's blocks that `uncovered` names (their content was hidden in A); the
// background moves (want_x, want_y) from A to B. For each set: how many blocks have a vector that is not the background's
// motion (not within GeneratorSetting::kSameMotion of it, across plus down: a background whose motion is not whole has
// neighbouring whole vectors) after the smoothing (a vector won by chance), their mean-removed sums and how many of those are
// at most half of kCutBlockSad (the ones a keep-own rule that also needs "own sum low" would still keep), and what the
// forward-backward check finds and gives them. Then the whole frame's check figures.
void PrintNoMatchBlocks(FrameGenerator &gen, const char *scene, const std::function<bool(int, int)> &covered,
			const std::function<bool(int, int)> &uncovered, double want_x, double want_y)
{
	std::vector<MotionVector> smoothed[2], finished[2];
	uint32_t bw = 0, bh = 0;
	FrameGenerator::CheckFigures figures;
	const bool read = gen.readField(FrameGenerator::Field::ForwardSmoothed, &smoothed[0], &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::BackwardSmoothed, &smoothed[1], &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Forward, &finished[0], &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Backward, &finished[1], &bw, &bh) && gen.readCheckFigures(&figures);
	if (!read) {
		Line(std::string("generator bench, ") + scene + "'s blocks with no true match: the fields could not be read");
		return;
	}
	std::string text = std::string("generator bench, ") + scene + "'s blocks with no true match (printed, not judged): ";
	for (int d = 0; d < 2; ++d) {
		const std::function<bool(int, int)> &in_set = d == 0 ? covered : uncovered;
		const double wx = d == 0 ? want_x : 0.0 - want_x; // 0.0 - 0.0 is 0, not -0
		const double wy = d == 0 ? want_y : 0.0 - want_y;
		auto background = [&](const MotionVector &m) {
			return std::fabs(m.x - wx) + std::fabs(m.y - wy) <= (double)GeneratorSetting::kSameMotion;
		};
		size_t blocks = 0, stray = 0, low = 0, inconsistent = 0, filled = 0, right = 0;
		uint32_t least = 0xffffffffu, most = 0;
		std::string others; // the first blocks of the set whose finished vector is not the background's
		for (uint32_t by = 0; by < bh; ++by)
			for (uint32_t bx = 0; bx < bw; ++bx) {
				if (!in_set((int)bx, (int)by))
					continue;
				const MotionVector &v = smoothed[d][(size_t)by * bw + bx];
				const MotionVector &f = finished[d][(size_t)by * bw + bx];
				++blocks;
				if (!background(v)) {
					++stray;
					least = std::min(least, v.sad);
					most = std::max(most, v.sad);
					low += v.sad <= GeneratorSetting::kCutBlockSad / 2 ? 1 : 0;
				}
				inconsistent += f.check != MotionVector::kConsistent ? 1 : 0;
				filled += f.check == MotionVector::kFilled ? 1 : 0;
				if (background(f)) {
					++right;
				} else if (blocks - right <= 4) {
					char one[120];
					std::snprintf(one, sizeof(one), "%s(%u, %u) %s (%d, %d) sum %u (smoothed (%d, %d) sum %u)",
						      others.empty() ? "" : ", ", bx, by,
						      f.check == MotionVector::kConsistent ? "consistent" : "inconsistent", f.x, f.y, f.sad, v.x,
						      v.y, v.sad);
					others += one;
				}
			}
		char sums[160] = "";
		if (stray)
			std::snprintf(sums, sizeof(sums), " (their mean-removed sums %u to %u, %zu of them at most %u, half the cut "
				      "threshold)", least, most, low, GeneratorSetting::kCutBlockSad / 2);
		char part[640];
		std::snprintf(part, sizeof(part), "%sthe %zu blocks of %s: after the smoothing %zu have a vector that is not the "
			      "background's motion (more than %d pixels from (%g, %g))%s; finished (after the check), %zu are not answered by "
			      "the other field and %zu of them are filled; %zu have the background's motion%s%s", d ? "; of " : "of ", blocks,
			      d == 0 ? "A whose content B covers" : "B whose content A covered", stray, GeneratorSetting::kSameMotion, wx, wy,
			      sums, inconsistent, filled, right, others.empty() ? "" : ", the first others: ", others.c_str());
		text += part;
	}
	char whole[480];
	std::snprintf(whole, sizeof(whole), "; in the whole frame the other field does not answer %u forward and %u backward blocks "
		      "after the repair, or answers them only by chance (%u and %u repaired), of which %u and %u are filled; %u and %u "
		      "blocks match badly; the pair's noise cost %u", figures.unanswered[0], figures.unanswered[1], figures.repaired[0],
		      figures.repaired[1], figures.filled[0], figures.filled[1], figures.poor[0], figures.poor[1], figures.noise);
	Line(text + whole);
}

// A copy with independent grain on every channel of every pixel: up to `levels` levels up or down, a fixed pseudo-random
// pattern from `seed`.
std::vector<uint8_t> WithGrain(std::vector<uint8_t> picture, int levels, uint32_t seed)
{
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t x = 0; x < kW; ++x)
			for (uint32_t c = 0; c < 3; ++c) {
				uint8_t &v = picture[((size_t)y * kW + x) * 4 + c];
				const int offset = (int)(Hash((int)x, (int)y, seed + c) % (uint32_t)(2 * levels + 1)) - levels;
				v = (uint8_t)std::min(255, std::max(0, (int)v + offset));
			}
	return picture;
}

// The grain of the grain scenes: up to 4 levels up or down in every channel.
constexpr int kGrainLevels = 4;

// Letterbox bars: kLetterboxRows rows of black at the top and at the bottom of the frame, as 2.39:1 film shows in a 16:9 frame
// (a quarter of the frame).
constexpr uint32_t kLetterboxRows = 140;

// A copy of a kW x kH picture with the letterbox bars over it: digital black, with no grain.
std::vector<uint8_t> WithLetterbox(std::vector<uint8_t> picture)
{
	for (uint32_t y = 0; y < kH; ++y) {
		if (y >= kLetterboxRows && y < kH - kLetterboxRows)
			continue;
		for (uint32_t x = 0; x < kW; ++x) {
			uint8_t *p = &picture[((size_t)y * kW + x) * 4];
			p[0] = p[1] = p[2] = 0;
			p[3] = 255;
		}
	}
	return picture;
}

// A box scene's frames: the pictures a and b as they are, or each with grain of its own (kGrainLevels, a fixed pattern from
// `seed` in A and another from seed + 10 in B); with `letterbox`, the letterbox bars over them after the grain.
bool UploadPair(GenBench &bench, const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, uint32_t seed, BenchFrame *fa,
		BenchFrame *fb, bool letterbox = false)
{
	std::vector<uint8_t> grain_a = seed == 0 ? a : WithGrain(a, kGrainLevels, seed);
	std::vector<uint8_t> grain_b = seed == 0 ? b : WithGrain(b, kGrainLevels, seed + 10);
	if (letterbox) {
		grain_a = WithLetterbox(std::move(grain_a));
		grain_b = WithLetterbox(std::move(grain_b));
	}
	return bench.upload(grain_a, fa) && bench.upload(grain_b, fb);
}

// The pair's noise cost of the generator's last pair (printed), judged to be at least `least` and at most `most`; `what` is the
// check's text.
void CheckNoiseCost(FrameGenerator &gen, const std::string &scene, uint32_t least, uint32_t most, const std::string &what)
{
	FrameGenerator::CheckFigures f;
	const bool read = gen.readCheckFigures(&f);
	Line("generator bench, " + scene + ": " + (read ? "the pair's noise cost " + std::to_string(f.noise)
							 : std::string("the noise cost not read")));
	Check(read && f.noise >= least && f.noise <= most, what);
}

void CheckBoxScene(GenBench &bench, const char *scene, const char *box_name, const std::vector<uint8_t> &a,
		   const std::vector<uint8_t> &b, const BenchFrame &fa, const BenchFrame &fb, uint64_t pair_key, const BoxMotion &m,
		   double limit);
void PrintBoxNoMatch(FrameGenerator &gen, const char *scene, const BoxMotion &m);

// The pictures of a box moving over a still picture `background` (kW x kH): the box's pattern `box` (kOccW x kOccH) at (x, y)
// in A, and moved (kOccVx, kOccVy) and kOccBrighter levels brighter in B. Returns the scene's motion (its background reads
// `background`, which must outlive it).
BoxMotion OcclusionScene(const std::vector<uint8_t> &background, const std::vector<uint8_t> &box, int x, int y,
			 std::vector<uint8_t> *a, std::vector<uint8_t> *b)
{
	*a = background;
	*b = background;
	for (int py = 0; py < kOccH; ++py)
		for (int px = 0; px < kOccW; ++px)
			for (int c = 0; c < 4; ++c) {
				const uint8_t v = box[((size_t)py * kOccW + (size_t)px) * 4 + (size_t)c];
				(*a)[((size_t)(y + py) * kW + (size_t)(x + px)) * 4 + (size_t)c] = v;
				(*b)[((size_t)(y + kOccVy + py) * kW + (size_t)(x + kOccVx + px)) * 4 + (size_t)c] =
					c < 3 ? (uint8_t)std::min((int)v + kOccBrighter, 255) : v;
			}
	const std::vector<uint8_t> *picture = &background;
	return BoxMotion{(double)x, (double)y, kOccVx, kOccVy, 0.0, 0.0, [picture](double cx, double cy, int c, double) {
				 return (double)(*picture)[((size_t)cy * kW + (size_t)cx) * 4 + (size_t)c];
			 }};
}

// A box moving over a still patterned background, at t = 1/3, 1/2 and 3/4 (the box 8.33, 12.5 and 18.75 pixels on across, not
// whole pixels): inside the box, the strip it has left (background in A's box, visible at t) and the strip it is moving to
// cover (background in B's box, visible at t), both against the still background (CheckBoxScene). Then the blocks with no
// true match. Then the same with independent grain in A and in B, against the pictures without grain (a mean of at most 3
// levels a region: the grain itself averages about 2). Then the box off the 8-pixel block grid in both frames (kOffGrid: at
// (+4, +4) and (+3, +5) from a block's corner in A, so at (+5, +6) and (+4, +7) in B), without and with grain: blocks of both
// frames straddle its edges; and at (+1, +7) and (+7, +1) (kThinOffGrid: a part of the box only 1 pixel wide or high in some of
// A's blocks, so at (+2, +1) and (+0, +3) in B). Then the box over a low-contrast picture (levels 16 to 40, the dark grain
// scene of CheckCuts) with grain, where grain costs a true match of the background more than a fixed floor allows. Then the
// scene with grain under letterbox bars (kLetterboxRows of black at the top and bottom, a quarter of the frame; the grain of
// the scene without them): blocks with no variation at all must not pull the pair's noise cost to the value of a picture
// without grain. The pair's noise cost of the scene with grain is judged with and without the bars (at least
// kGrainNoiseLeast). Then a box of the low-contrast picture's own levels over it, printed, not judged: a known limit of the
// motion search.
struct OffGrid {
	int dx, dy;
	const char *name;
};
constexpr OffGrid kOffGrid[2] = {{4, 4, "(+4, +4)"}, {3, 5, "(+3, +5)"}};
constexpr OffGrid kThinOffGrid[2] = {{1, 7, "(+1, +7)"}, {7, 1, "(+7, +1)"}};
// The pair's noise cost judged: at most kCleanNoiseMost for a picture without grain moving half pixels (it measures about 12),
// at least kGrainNoiseLeast for one with grain of kGrainLevels (about 120).
constexpr uint32_t kCleanNoiseMost = 16;
constexpr uint32_t kGrainNoiseLeast = 60;

std::string RegionText(const RegionFigures &r);
void PrintBoxScene(GenBench &bench, const char *scene, const char *why, const std::vector<uint8_t> &a,
		   const std::vector<uint8_t> &b, const BenchFrame &fa, const BenchFrame &fb, uint64_t pair_key, const BoxMotion &m);

void CheckOcclusion(GenBench &bench, const Scenes &s)
{
	const std::vector<uint8_t> background = PanFrame(s.pan_canvas, 0, 0);
	const std::vector<uint8_t> box = PatternCanvas((uint32_t)kOccW, (uint32_t)kOccH, 55, 30.0, 200.0);
	const std::vector<uint8_t> dim_background = PanFrame(s.dim_canvas, 0, 0);
	const std::vector<uint8_t> dim_box = PatternCanvas((uint32_t)kOccW, (uint32_t)kOccH, 55, 16.0, 24.0);
	struct Variant {
		std::string scene;
		std::string made;
		int dx, dy;
		uint32_t grain;
		bool dim;
		uint64_t key;
		double limit;               // 0: printed, not judged
		bool letterbox = false;     // the letterbox bars over both frames (after the grain)
		bool grain_noise = false;   // the pair's noise cost judged at least kGrainNoiseLeast
		bool dim_box = false;       // the box of the low-contrast picture's levels too
	};
	std::vector<Variant> variants = {
		{"the occlusion scene", "the occlusion scene's pictures are made", 0, 0, 0, false, 8, 2.0},
		{"the occlusion scene with grain", "the occlusion scene's pictures with grain are made", 0, 0, 801, false, 20, 3.0, false,
		 true}};
	for (int i = 0; i < 2; ++i) {
		const std::string where = std::string(" off the block grid ") + kOffGrid[i].name;
		variants.push_back({"the occlusion scene" + where, "the occlusion scene's pictures" + where + " are made", kOffGrid[i].dx,
				    kOffGrid[i].dy, 0, false, 30u + (uint64_t)i, 2.0});
		variants.push_back({"the occlusion scene with grain" + where, "the occlusion scene's pictures with grain" + where +
				    " are made", kOffGrid[i].dx, kOffGrid[i].dy, 831u + 20u * (uint32_t)i, false, 32u + (uint64_t)i, 3.0});
	}
	for (int i = 0; i < 2; ++i) {
		const std::string where = std::string(" off the block grid ") + kThinOffGrid[i].name;
		variants.push_back({"the occlusion scene" + where, "the occlusion scene's pictures" + where + " are made",
				    kThinOffGrid[i].dx, kThinOffGrid[i].dy, 0, false, 40u + 2u * (uint64_t)i, 2.0});
		variants.push_back({"the occlusion scene with grain" + where, "the occlusion scene's pictures with grain" + where +
				    " are made", kThinOffGrid[i].dx, kThinOffGrid[i].dy, 951u + 20u * (uint32_t)i, false,
				    41u + 2u * (uint64_t)i, 3.0});
	}
	variants.push_back({"the low-contrast occlusion scene with grain", "the low-contrast occlusion scene's pictures are made", 0,
			    0, 871, true, 34, 3.0});
	variants.push_back({"the letterboxed occlusion scene with grain", "the letterboxed occlusion scene's pictures with grain are "
			    "made", 0, 0, 801, false, 44, 3.0, true, true});
	variants.push_back({"a low-contrast box over the low-contrast picture with grain", "the low-contrast box's pictures are made",
			    0, 0, 991, true, 45, 0.0, false, false, true});
	for (const Variant &v : variants) {
		std::vector<uint8_t> a, b;
		const BoxMotion motion = OcclusionScene(v.dim ? dim_background : background, v.dim_box ? dim_box : box, kOccX + v.dx,
							kOccY + v.dy, &a, &b);
		// The bars go on twice, on purpose: here on the scene's pictures without grain (CheckBoxScene is given them), and in
		// UploadPair again after the grain, so that the uploaded frames' bars are digital black too (the same black: the second
		// pass changes nothing where the first one drew).
		if (v.letterbox) {
			a = WithLetterbox(std::move(a));
			b = WithLetterbox(std::move(b));
		}
		BenchFrame fa, fb;
		const bool uploaded = UploadPair(bench, a, b, v.grain, &fa, &fb, v.letterbox);
		Check(uploaded, v.made);
		if (!uploaded)
			return;
		if (v.limit <= 0.0) {
			PrintBoxScene(bench, v.scene.c_str(), "a known limit of the motion search", a, b, fa, fb, v.key, motion);
			continue;
		}
		CheckBoxScene(bench, v.scene.c_str(), "the moving box", a, b, fa, fb, v.key, motion, v.limit);
		if (v.grain_noise)
			CheckNoiseCost(bench.generator(), v.scene, kGrainNoiseLeast, 0xffffffffu, v.scene + ": the pair's noise cost is "
				       "at least " + std::to_string(kGrainNoiseLeast) + " (the grain's, not the value of a picture without grain)");
	}
}

// A box scene's frames at t = 1/3, 1/2 and 3/4 (MeasureBox), printed, not judged (`why`), and the pair's noise cost.
void PrintBoxScene(GenBench &bench, const char *scene, const char *why, const std::vector<uint8_t> &a,
		   const std::vector<uint8_t> &b, const BenchFrame &fa, const BenchFrame &fb, uint64_t pair_key, const BoxMotion &m)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> out;
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	std::string text = std::string("generator bench, ") + scene + " (printed, not judged: " + why + "):";
	for (const double t : moments) {
		const bool made = gen.makeFrame(fa.srv.Get(), fb.srv.Get(), pair_key, (float)t) && ReadOutput(bench, &out);
		char moment[40];
		std::snprintf(moment, sizeof(moment), " at t = %.3f", t);
		if (!made) {
			text += std::string(moment) + " the frame could not be made;";
			continue;
		}
		const BoxFigures f = MeasureBox(out, a, b, m, t);
		text += std::string(moment) + " inside the box " + RegionText(f.inside) + ", the strip it has left " +
			RegionText(f.uncovered) + ", the strip it is covering " + RegionText(f.covered) + ";";
	}
	Line(text + " " + NoiseText(gen));
}

// A box scene's frames at t = 1/3, 1/2 and 3/4 (MeasureBox; a and b: the pictures of fa and fb without grain), each region
// judged at a mean of at most `limit` levels; then its blocks with no true match (PrintBoxNoMatch).
void CheckBoxScene(GenBench &bench, const char *scene, const char *box_name, const std::vector<uint8_t> &a,
		   const std::vector<uint8_t> &b, const BenchFrame &fa, const BenchFrame &fb, uint64_t pair_key, const BoxMotion &m,
		   double limit)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> out;
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	char line[560];
	char what[240];
	for (const double t : moments) {
		const bool made = gen.makeFrame(fa.srv.Get(), fb.srv.Get(), pair_key, (float)t) && ReadOutput(bench, &out);
		BoxFigures f;
		if (made)
			f = MeasureBox(out, a, b, m, t);
		std::snprintf(line, sizeof(line), "generator bench, %s at t = %.3f (the box %.2f pixels right, %.2f down of its place in A): "
			      "inside the box mean %.3f, largest %.1f of 255 (%zu pixels); the strip it has left mean %.3f, largest %.1f "
			      "(%zu pixels); the strip it is covering mean %.3f, largest %.1f (%zu pixels)", scene, t, m.vx * t, m.vy * t,
			      f.inside.mean, f.inside.largest, f.inside.pixels, f.uncovered.mean, f.uncovered.largest, f.uncovered.pixels,
			      f.covered.mean, f.covered.largest, f.covered.pixels);
		Line(line);
		std::snprintf(what, sizeof(what), "%s: inside %s at t = %.3f the picture is A's and B's box mixed by t (mean at most %.0f "
			      "of 255 from the processor's own mix)", scene, box_name, t, limit);
		Check(made && f.inside.pixels > 0 && f.inside.mean <= limit, what);
		std::snprintf(what, sizeof(what), "%s: the strip %s has left shows the background in place at t = %.3f (mean at most %.0f)",
			      scene, box_name, t, limit);
		Check(made && f.uncovered.pixels > 0 && f.uncovered.mean <= limit, what);
		std::snprintf(what, sizeof(what), "%s: the strip %s is covering shows the background in place at t = %.3f (mean at most "
			      "%.0f)", scene, box_name, t, limit);
		Check(made && f.covered.pixels > 0 && f.covered.mean <= limit, what);
	}
	PrintBoxNoMatch(gen, scene, m);
}

// A box scene's blocks with no true match (PrintNoMatchBlocks): A's blocks wholly inside B's box moved back by the background's
// motion (the background B's box covers) and not touching A's box, and B's blocks wholly inside A's box moved on by it (the
// background A's box covered) and not touching B's box.
void PrintBoxNoMatch(FrameGenerator &gen, const char *scene, const BoxMotion &m)
{
	auto inside_rect = [&](int bx, int by, int x0, int y0) {
		return bx * 8 >= x0 && bx * 8 + 8 <= x0 + m.w && by * 8 >= y0 && by * 8 + 8 <= y0 + m.h;
	};
	auto touches_rect = [&](int bx, int by, int x0, int y0) {
		return bx * 8 < x0 + m.w && bx * 8 + 8 > x0 && by * 8 < y0 + m.h && by * 8 + 8 > y0;
	};
	// The sets use the background's motion in whole pixels (a motion that is not whole: the nearest whole vector); the vectors
	// are compared with the motion itself.
	const int ax = (int)m.x, ay = (int)m.y, bx0 = (int)(m.x + m.vx), by0 = (int)(m.y + m.vy);
	const int gx = (int)std::lround(m.bg_vx), gy = (int)std::lround(m.bg_vy);
	PrintNoMatchBlocks(gen, scene,
			   [&](int bx, int by) { return inside_rect(bx, by, bx0 - gx, by0 - gy) && !touches_rect(bx, by, ax, ay); },
			   [&](int bx, int by) { return inside_rect(bx, by, ax + gx, ay + gy) && !touches_rect(bx, by, bx0, by0); }, m.bg_vx,
			   m.bg_vy);
}

// An object over a moving background: the pan's background moves (kMovingBgX, kMovingBgY) per pair and the occlusion scene's
// box moves (25, 10) from (800, 480) over it (CheckBoxScene; the background at t is the pan's canvas moved by t of its motion,
// bilinear). Then the same with independent grain in A and in B (against the pictures without grain, a mean of at most 3 a
// region), and with the background moving (kSubPixelBgX, kSubPixelBgY), not whole pixels (B's background bilinear), so that
// its vectors are split between neighbouring whole ones while the box's are not; the time of that pair's two fields (the
// check's repair works on many more blocks of a background whose motion is not whole). Then the box off the block grid in
// both frames (kOffGrid), without and with grain. Then a box of kLargeBoxW x kLargeBoxH pixels, more than half the fill window
// across (GeneratorSetting::kFillWindow positions kFillStride blocks apart, 264 pixels), so that a block beside it can see
// more of the box than of the background: judged over the background moving (kSubPixelBgX, kSubPixelBgY), whose vectors
// split, and printed (not judged) over the whole-pixel one at t = 1/2.
constexpr int kMovingBgX = -16;
constexpr int kMovingBgY = 8;
constexpr double kSubPixelBgX = -16.5;
constexpr double kSubPixelBgY = 8.5;
constexpr int kLargeBoxW = 320;
constexpr int kLargeBoxH = 240;

// The pictures of an object over a background moving (bg_x, bg_y) per pair: A the pan's picture, B its canvas moved by that
// (bilinear for a motion that is not whole), with a patterned box of w x h pixels at (x, y) in A and moved (kOccVx, kOccVy) in
// B. Returns the scene's motion.
BoxMotion MovingBackgroundScene(const Scenes &s, double bg_x, double bg_y, int w, int h, int x, int y, std::vector<uint8_t> *a,
				std::vector<uint8_t> *b)
{
	const std::vector<uint8_t> box = PatternCanvas((uint32_t)w, (uint32_t)h, 55, 30.0, 200.0);
	*a = PanFrame(s.pan_canvas, 0, 0);
	*b = ShiftedFrame(s.pan_canvas, kCanvasW, kCanvasH, 32.0, 16.0, bg_x, bg_y);
	PutPattern(a, box, w, h, x, y);
	PutPattern(b, box, w, h, x + kOccVx, y + kOccVy);
	const std::vector<uint8_t> *canvas = &s.pan_canvas;
	return BoxMotion{(double)x, (double)y, kOccVx, kOccVy, bg_x, bg_y,
			 [canvas, bg_x, bg_y](double cx, double cy, int c, double t) {
				 return SamplePicture(*canvas, kCanvasW, kCanvasH, cx + 32.0 - bg_x * t, cy + 16.0 - bg_y * t, c);
			 },
			 w, h};
}

void CheckMovingBackground(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	struct Variant {
		std::string scene;
		std::string made;
		double bg_x, bg_y;
		int w, h, dx, dy;
		uint32_t grain;
		uint64_t key;
		double limit;
		bool timed = false; // the time of the pair's two fields is judged
	};
	std::vector<Variant> variants = {
		{"the object over a moving background", "the moving background scene's pictures are made", kMovingBgX, kMovingBgY, kOccW,
		 kOccH, 0, 0, 0, 12, 2.0},
		{"the object over a moving background with grain", "the moving background scene's pictures with grain are made",
		 kMovingBgX, kMovingBgY, kOccW, kOccH, 0, 0, 811, 21, 3.0},
		{"the object over a background moving (-16.5, 8.5)", "the sub-pixel moving background scene's pictures are made",
		 kSubPixelBgX, kSubPixelBgY, kOccW, kOccH, 0, 0, 0, 22, 2.0, true}};
	for (int i = 0; i < 2; ++i) {
		const std::string where = std::string(" off the block grid ") + kOffGrid[i].name;
		variants.push_back({"the object over a moving background" + where, "the moving background scene's pictures" + where +
				    " are made", kMovingBgX, kMovingBgY, kOccW, kOccH, kOffGrid[i].dx, kOffGrid[i].dy, 0, 36u + (uint64_t)i,
				    2.0});
		variants.push_back({"the object over a moving background with grain" + where, "the moving background scene's pictures "
				    "with grain" + where + " are made", kMovingBgX, kMovingBgY, kOccW, kOccH, kOffGrid[i].dx,
				    kOffGrid[i].dy, 911u + 20u * (uint32_t)i, 38u + (uint64_t)i, 3.0});
	}
	variants.push_back({"the 320 by 240 box over a background moving (-16.5, 8.5)", "the large box's pictures over the "
			    "sub-pixel moving background are made", kSubPixelBgX, kSubPixelBgY, kLargeBoxW, kLargeBoxH, 0, 0, 0, 35, 2.0});
	char line[400];
	for (const Variant &v : variants) {
		std::vector<uint8_t> a, b;
		const BoxMotion motion = MovingBackgroundScene(s, v.bg_x, v.bg_y, v.w, v.h, kOccX + v.dx, kOccY + v.dy, &a, &b);
		BenchFrame fa, fb;
		const bool uploaded = UploadPair(bench, a, b, v.grain, &fa, &fb);
		Check(uploaded, v.made);
		if (!uploaded)
			return;
		CheckBoxScene(bench, v.scene.c_str(), "the box", a, b, fa, fb, v.key, motion, v.limit);
		if (!v.timed)
			continue;
		// The repair's work on a background whose motion is not whole.
		const GenBench::Timing ms = bench.timedRuns([&] { gen.computeMotion(fa.srv.Get(), fb.srv.Get(), 0); }, 3.0);
		std::snprintf(line, sizeof(line), "generator bench, both motion fields of the pair with the background moving (-16.5, 8.5) "
			      "(A to B and B to A, with their check): min %.3f ms (median %.3f, max %.3f of %zu) on the graphics card (the "
			      "limit is 3 ms, judged on the minimum)", ms.min, ms.median, ms.max, ms.runs);
		Line(line);
		Check(ms.min >= 0.0 && ms.min <= 3.0, "both motion fields of a 1920x1080 pair whose background moves (-16.5, 8.5) take at "
						      "most 3 ms of graphics-card time (the least of the runs)");
	}
	// The large box over the whole-pixel background, at t = 1/2.
	std::vector<uint8_t> a, b, out;
	const BoxMotion large = MovingBackgroundScene(s, kMovingBgX, kMovingBgY, kLargeBoxW, kLargeBoxH, kOccX, kOccY, &a, &b);
	BenchFrame fa, fb;
	const bool made = UploadPair(bench, a, b, 0, &fa, &fb) && gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 23, 0.5f) &&
			  ReadOutput(bench, &out);
	BoxFigures f;
	if (made)
		f = MeasureBox(out, a, b, large, 0.5);
	const std::string text = "generator bench, a box of " + std::to_string(kLargeBoxW) + " by " + std::to_string(kLargeBoxH) +
				 " pixels over the moving background at t = 0.500 (printed, not judged: more than half the fill window "
				 "across): inside the box " + RegionText(f.inside) + "; the strip it has left " + RegionText(f.uncovered) +
				 "; the strip it is covering " + RegionText(f.covered);
	Line(made ? text : "generator bench, the box of 320 by 240 pixels: the frame could not be made");
	if (made)
		PrintBoxNoMatch(gen, "the 320 by 240 box over the moving background", large);
}

// Parallax: two bands of their own patterns, the upper 55 % of the frame moving (kUpperVx, 0) per pair and the lower 45 %
// (kLowerVx, 0), and the occlusion scene's box moving (25, 10) across the lower band from (800, 760), (37, 10) against the
// band, so that the strips it leaves and covers are wide at every t. Frames 0, 1 and 2 make two consecutive pairs of the same
// motion. Each band's canvas is the frame's size plus 64 pixels on each side across.
constexpr int kBandRow = 594; // the first row of the lower band
constexpr int kUpperVx = 24;
constexpr int kLowerVx = -12;
constexpr int kParallaxBoxX = 800;
constexpr int kParallaxBoxY = 760;
constexpr uint32_t kBandCanvasW = kW + 128;

struct Parallax {
	std::vector<uint8_t> upper, lower, box; // the canvases and the box's pattern
	// The background without the box at the pixel centre (cx, cy) at the moment `when` (in pairs from frame 0).
	double background(double cx, double cy, int c, double when) const
	{
		return cy < kBandRow ? SamplePicture(upper, kBandCanvasW, kCanvasH, cx + 64.0 - kUpperVx * when, cy + 16.0, c)
				     : SamplePicture(lower, kBandCanvasW, kCanvasH, cx + 64.0 - kLowerVx * when, cy + 16.0, c);
	}
	std::vector<uint8_t> frame(int k) const
	{
		const std::vector<uint8_t> top = ShiftedFrame(upper, kBandCanvasW, kCanvasH, 64.0, 16.0, kUpperVx * k, 0.0);
		std::vector<uint8_t> out = ShiftedFrame(lower, kBandCanvasW, kCanvasH, 64.0, 16.0, kLowerVx * k, 0.0);
		std::memcpy(out.data(), top.data(), (size_t)kBandRow * kW * 4);
		PutPattern(&out, box, kOccW, kOccH, kParallaxBoxX + kOccVx * k, kParallaxBoxY + kOccVy * k);
		return out;
	}
};

// The five regions of a parallax frame at t of the pair starting at frame k: each band (shrunk by 2 pixels at the frame's top
// and bottom, 32 pixels left out at the left and right edges, where content comes in and goes out, 8 pixels each side of the
// bands' boundary, and the box's area: both boxes of the pair and 8 pixels around them) against the band moved by t, then the
// box's three regions (MeasureBox).
struct ParallaxFigures {
	RegionFigures upper, lower;
	BoxFigures box;
};

ParallaxFigures MeasureParallax(const Parallax &p, const std::vector<uint8_t> &out, const std::vector<uint8_t> &a,
				const std::vector<uint8_t> &b, int k, double t)
{
	const double x0 = kParallaxBoxX + kOccVx * k - 8.0, y0 = kParallaxBoxY + kOccVy * k - 8.0;
	const double x1 = x0 + kOccVx + kOccW + 16.0, y1 = y0 + kOccVy + kOccH + 16.0;
	auto band = [&](double cx, double cy, bool upper) {
		const bool rows = upper ? (cy >= 2.0 && cy < kBandRow - 8.0) : (cy >= kBandRow + 8.0 && cy < kH - 2.0);
		const bool in_box_area = cx >= x0 && cx < x1 && cy >= y0 && cy < y1;
		return rows && cx >= 32.0 && cx < kW - 32.0 && !in_box_area;
	};
	auto reference = [&](int x, int y, int c) { return p.background(x + 0.5, y + 0.5, c, k + t); };
	ParallaxFigures f;
	f.upper = Region(out, [&](double cx, double cy) { return band(cx, cy, true); }, reference);
	f.lower = Region(out, [&](double cx, double cy) { return band(cx, cy, false); }, reference);
	const BoxMotion motion = {(double)(kParallaxBoxX + kOccVx * k), (double)(kParallaxBoxY + kOccVy * k), kOccVx, kOccVy, kLowerVx, 0.0,
				  [&](double cx, double cy, int c, double when) { return p.background(cx, cy, c, k + when); }};
	f.box = MeasureBox(out, a, b, motion, t);
	return f;
}

// A region's figures as text: mean, largest and pixels, or "none" for a region with no pixel.
std::string RegionText(const RegionFigures &r)
{
	if (r.pixels == 0)
		return "none (thinner than the 4 pixels its borders lose)";
	char text[96];
	std::snprintf(text, sizeof(text), "mean %.3f, largest %.1f (%zu pixels)", r.mean, r.largest, r.pixels);
	return text;
}

std::string ParallaxText(const ParallaxFigures &f)
{
	return "the upper band " + RegionText(f.upper) + "; the lower band " + RegionText(f.lower) + "; inside the box " +
	       RegionText(f.box.inside) + "; the strip it has left " + RegionText(f.box.uncovered) + "; the strip it is covering " +
	       RegionText(f.box.covered);
}

// The parallax scene: the first pair at t = 1/3, 1/2 and 3/4, every region judged at a mean of at most 2 levels; then the second
// pair at t = 1/2, whose every region's mean must be within 0.5 of the first pair's (nothing global flips between pairs).
void CheckParallax(GenBench &bench)
{
	FrameGenerator &gen = bench.generator();
	Parallax p;
	p.upper = PatternCanvas(kBandCanvasW, kCanvasH, 1, 40.0, 175.0);
	p.lower = PatternCanvas(kBandCanvasW, kCanvasH, 3, 40.0, 175.0);
	p.box = PatternCanvas((uint32_t)kOccW, (uint32_t)kOccH, 55, 30.0, 200.0);
	const std::vector<uint8_t> frames[3] = {p.frame(0), p.frame(1), p.frame(2)};
	BenchFrame textures[3];
	const bool uploaded = bench.upload(frames[0], &textures[0]) && bench.upload(frames[1], &textures[1]) &&
			      bench.upload(frames[2], &textures[2]);
	Check(uploaded, "the parallax scene's pictures are made");
	if (!uploaded)
		return;
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	std::vector<uint8_t> out;
	char line[640];
	char what[240];
	ParallaxFigures half[2];
	for (const double t : moments) {
		const bool made = gen.makeFrame(textures[0].srv.Get(), textures[1].srv.Get(), FrameGenerator::PairKey(1000, 1001), (float)t) &&
				  ReadOutput(bench, &out);
		ParallaxFigures f;
		if (made)
			f = MeasureParallax(p, out, frames[0], frames[1], 0, t);
		if (t == 0.5)
			half[0] = f;
		std::snprintf(line, sizeof(line), "generator bench, the parallax scene, the first pair at t = %.3f: %s", t, ParallaxText(f).c_str());
		Line(line);
		const RegionFigures *regions[5] = {&f.upper, &f.lower, &f.box.inside, &f.box.uncovered, &f.box.covered};
		const char *names[5] = {"the upper band moves as a whole", "the lower band moves as a whole",
					"inside the box the picture is A's and B's box mixed by t",
					"the strip the box has left shows the band in place", "the strip the box is covering shows the band in place"};
		for (int r = 0; r < 5; ++r) {
			std::snprintf(what, sizeof(what), "the parallax scene: %s at t = %.3f (mean at most 2)", names[r], t);
			Check(made && regions[r]->pixels > 0 && regions[r]->mean <= 2.0, what);
		}
	}
	PrintBoxNoMatch(gen, "the parallax scene's first pair",
			BoxMotion{kParallaxBoxX, kParallaxBoxY, kOccVx, kOccVy, kLowerVx, 0.0, nullptr});
	const bool made = gen.makeFrame(textures[1].srv.Get(), textures[2].srv.Get(), FrameGenerator::PairKey(1001, 1002), 0.5f) &&
			  ReadOutput(bench, &out);
	if (made)
		half[1] = MeasureParallax(p, out, frames[1], frames[2], 1, 0.5);
	std::snprintf(line, sizeof(line), "generator bench, the parallax scene, the second pair at t = 0.500: %s", ParallaxText(half[1]).c_str());
	Line(std::string(line) + "; " + NoiseText(gen));
	// A flip between pairs shows in the bands and in the strips (which layer is taken for the background); inside the box the
	// second pair's box lies elsewhere against the block grid, so its error is judged on its own.
	const RegionFigures *first[4] = {&half[0].upper, &half[0].lower, &half[0].box.uncovered, &half[0].box.covered};
	const RegionFigures *second[4] = {&half[1].upper, &half[1].lower, &half[1].box.uncovered, &half[1].box.covered};
	double largest_step = 0.0;
	for (int r = 0; r < 4; ++r)
		largest_step = std::max(largest_step, std::fabs(first[r]->mean - second[r]->mean));
	std::snprintf(line, sizeof(line), "generator bench, the parallax scene's two consecutive pairs at t = 0.5: the means of the "
		      "bands and of the strips differ by at most %.3f", made ? largest_step : 256.0);
	Line(line);
	Check(made && largest_step <= 0.5, "the parallax scene's two consecutive pairs give each band and each strip the same error "
					   "at t = 0.5 within 0.5 (nothing flips between pairs)");
	Check(made && half[1].box.inside.pixels > 0 && half[1].box.inside.mean <= 2.0,
	      "the parallax scene, the second pair: inside the box the picture is A's and B's box mixed by t at t = 0.500 (mean at "
	      "most 2)");
}

// The fade: the pan's background, nothing moving, and B 8 levels brighter in every channel. Every vector of both fields is
// (0, 0), the pair is not a scene cut, and the frame at t = 1/3, 1/2 and 3/4 is A plus 8 t (a mean of at most 1 level; the
// largest difference printed).
constexpr int kFadeLevels = 8;

void CheckFade(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	std::vector<uint8_t> b = a;
	for (size_t i = 0; i < b.size(); i += 4)
		for (size_t c = 0; c < 3; ++c)
			b[i + c] = (uint8_t)std::min((int)b[i + c] + kFadeLevels, 255);
	BenchFrame fa, fb;
	const bool uploaded = bench.upload(a, &fa) && bench.upload(b, &fb);
	Check(uploaded, "the fade's pictures are made");
	if (!uploaded)
		return;
	std::vector<MotionVector> forward, backward;
	uint32_t bw = 0, bh = 0;
	FrameGenerator::CheckFigures figures;
	const bool read = gen.computeMotion(fa.srv.Get(), fb.srv.Get(), 10) &&
			  gen.readField(FrameGenerator::Field::Forward, &forward, &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Backward, &backward, &bw, &bh) && gen.readCheckFigures(&figures);
	size_t still = 0;
	double change = 0.0;
	for (size_t i = 0; read && i < forward.size(); ++i) {
		still += (forward[i].x == 0 && forward[i].y == 0 && backward[i].x == 0 && backward[i].y == 0) ? 1 : 0;
		change += forward[i].change;
	}
	char line[640];
	std::snprintf(line, sizeof(line), "generator bench, the fade (B %d levels brighter in every channel, nothing moving): %zu of "
		      "%zu blocks have (0, 0) in both fields; the forward field's mean brightness change %.3f levels; %s", kFadeLevels,
		      still, forward.size(), forward.empty() ? 0.0 : change / (double)forward.size(), CutText(figures).c_str());
	Line(line);
	Check(read && forward.size() == (size_t)bw * bh && bw == 240 && bh == 135 && still == forward.size(),
	      "in a fade every block of both motion fields has the vector (0, 0)");
	Check(read && !figures.cut, "a fade is not a scene cut");
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	std::vector<uint8_t> out;
	char what[200];
	for (const double t : moments) {
		const bool made = gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 10, (float)t) && ReadOutput(bench, &out);
		RegionFigures frame;
		if (made)
			frame = Region(out, [](double, double) { return true; },
				       [&](int x, int y, int c) { return (double)a[((size_t)y * kW + (size_t)x) * 4 + (size_t)c] + kFadeLevels * t; });
		std::snprintf(line, sizeof(line), "generator bench, the fade at t = %.3f against A plus %.2f levels: mean difference %.3f, "
			      "largest %.1f of 255 (%zu pixels)", t, kFadeLevels * t, frame.mean, frame.largest, frame.pixels);
		Line(line);
		std::snprintf(what, sizeof(what), "the frame at t = %.3f of a fade is A plus t times the change (a mean of at most 1 level)", t);
		Check(made && frame.pixels == (size_t)kW * kH && frame.mean <= 1.0, what);
	}
}

// The scene-cut rule on real content. Grain: the pan's picture, nothing moving, with independent grain of up to 4 levels in A
// and in B: not a cut, at least 9 of 10 blocks (0, 0), and the frame at t = 1/2 within a mean of 3 of the mean of A and B. Dark
// grain: the same over a dark low-contrast picture (levels 16 to 40): not a cut (its blocks that match badly printed). Flat to
// textured: A all black, B the pan's picture: a cut, every frame at t is A as it is; and the mirror, textured to flat (A the
// pan's picture, B all black): a cut too.
void CheckCuts(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	char line[720];
	char what[200];
	std::vector<uint8_t> out;
	const std::vector<uint8_t> dark = PanFrame(s.dim_canvas, 0, 0);
	struct Grain {
		const char *name;
		std::vector<uint8_t> a, b;
		uint64_t key;
	};
	const std::vector<uint8_t> pan = PanFrame(s.pan_canvas, 0, 0);
	const Grain grains[2] = {{"grain", WithGrain(pan, kGrainLevels, 701), WithGrain(pan, kGrainLevels, 702), 15},
				 {"dark grain", WithGrain(dark, kGrainLevels, 703), WithGrain(dark, kGrainLevels, 704), 16}};
	for (int g = 0; g < 2; ++g) {
		const Grain &scene = grains[g];
		BenchFrame fa, fb;
		std::vector<MotionVector> field;
		uint32_t bw = 0, bh = 0;
		FrameGenerator::CheckFigures figures;
		const bool read = bench.upload(scene.a, &fa) && bench.upload(scene.b, &fb) &&
				  gen.computeMotion(fa.srv.Get(), fb.srv.Get(), scene.key) && gen.readMotion(&field, &bw, &bh) &&
				  gen.readCheckFigures(&figures);
		size_t still = 0;
		for (const MotionVector &v : field)
			still += (v.x == 0 && v.y == 0) ? 1 : 0;
		const bool made = read && gen.makeFrame(fa.srv.Get(), fb.srv.Get(), scene.key, 0.5f) && ReadOutput(bench, &out);
		RegionFigures frame;
		if (made)
			frame = Region(out, [](double, double) { return true; }, [&](int x, int y, int c) {
				const size_t i = ((size_t)y * kW + (size_t)x) * 4 + (size_t)c;
				return 0.5 * ((double)scene.a[i] + (double)scene.b[i]);
			});
		std::snprintf(line, sizeof(line), "generator bench, %s (nothing moving, up to %d levels of grain, other grain in B): %s; "
			      "%zu of %zu blocks have (0, 0); the frame at t = 0.5 against the mean of A and B: mean %.3f, largest %.1f",
			      scene.name, kGrainLevels, CutText(figures).c_str(), still, field.size(), frame.mean, frame.largest);
		Line(line);
		std::snprintf(what, sizeof(what), "%s is not a scene cut", scene.name);
		Check(read && !figures.cut, what);
		if (g == 0) {
			Check(read && field.size() == (size_t)bw * bh && still * 10 >= field.size() * 9,
			      "with grain at least 9 of 10 blocks have the vector (0, 0)");
			Check(made && frame.mean <= 3.0, "with grain the frame at t = 0.5 is the mean of A and B within a mean of 3 levels");
		}
	}
	// Flat to textured, then textured to flat.
	std::vector<uint8_t> black((size_t)kW * kH * 4, 0);
	for (size_t i = 3; i < black.size(); i += 4)
		black[i] = 255;
	for (int mirror = 0; mirror < 2; ++mirror) {
		const std::vector<uint8_t> &a = mirror ? pan : black;
		const std::vector<uint8_t> &b = mirror ? black : pan;
		const uint64_t key = mirror ? 24 : 17;
		BenchFrame fa, fb;
		FrameGenerator::CheckFigures figures;
		const bool read = bench.upload(a, &fa) && bench.upload(b, &fb) && gen.computeMotion(fa.srv.Get(), fb.srv.Get(), key) &&
				  gen.readCheckFigures(&figures);
		size_t differing = 0;
		bool made = read;
		for (const double t : {1.0 / 3.0, 0.5, 0.75}) {
			const bool frame = made && gen.makeFrame(fa.srv.Get(), fb.srv.Get(), key, (float)t) && ReadOutput(bench, &out);
			made = frame;
			differing += frame ? DifferingPixels(out, a) : 0;
		}
		std::snprintf(line, sizeof(line), "generator bench, %s: %s; the frames at t = 1/3, 1/2 and 3/4 differ from A in %zu pixels",
			      mirror ? "textured to flat (A the pan's picture, B all black)" : "flat to textured (A all black, B the pan's picture)",
			      CutText(figures).c_str(), differing);
		Line(line);
		Check(read && made && figures.cut && differing == 0,
		      mirror ? "a cut from a textured picture to a flat black one is a scene cut: every frame at t is A as it is"
			     : "a cut from a flat black picture to a textured one is a scene cut: every frame at t is A as it is");
	}
}

// Sub-pixel motion: the pan's picture moving (12.5, 6.5) per pair (B the canvas moved by that, bilinear). At least 9 of 10
// blocks away from the edges have a vector within 1 pixel of the motion on each axis, and the frame at t = 1/2 away from the
// edges is within a mean of 2 levels of the canvas moved by (6.25, 3.25), bilinear. The pair's noise cost is at most
// kCleanNoiseMost, and so it is with the letterbox bars over both frames.
constexpr double kSubPixelX = 12.5;
constexpr double kSubPixelY = 6.5;

void CheckSubPixel(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const std::vector<uint8_t> b = ShiftedFrame(s.pan_canvas, kCanvasW, kCanvasH, 32.0, 16.0, kSubPixelX, kSubPixelY);
	BenchFrame fb;
	std::vector<MotionVector> field;
	uint32_t bw = 0, bh = 0;
	FrameGenerator::CheckFigures figures;
	const bool read = bench.upload(b, &fb) && gen.computeMotion(s.pan_a.srv.Get(), fb.srv.Get(), 18) &&
			  gen.readMotion(&field, &bw, &bh) && gen.readCheckFigures(&figures);
	size_t total = 0, within = 0;
	for (uint32_t by = 8; read && by + 8 < bh; ++by)
		for (uint32_t bx = 8; bx + 8 < bw; ++bx) {
			const MotionVector &v = field[(size_t)by * bw + bx];
			++total;
			within += (std::fabs(v.x - kSubPixelX) <= 1.0 && std::fabs(v.y - kSubPixelY) <= 1.0) ? 1 : 0;
		}
	std::vector<uint8_t> out;
	const bool made = read && gen.makeFrame(s.pan_a.srv.Get(), fb.srv.Get(), 18, 0.5f) && ReadOutput(bench, &out);
	RegionFigures frame;
	if (made)
		frame = Region(out, [](double cx, double cy) { return cx >= 64.0 && cx < kW - 64.0 && cy >= 64.0 && cy < kH - 64.0; },
			       [&](int x, int y, int c) {
				       return SamplePicture(s.pan_canvas, kCanvasW, kCanvasH, x + 0.5 + 32.0 - kSubPixelX / 2,
							    y + 0.5 + 16.0 - kSubPixelY / 2, c);
			       });
	char line[640];
	std::snprintf(line, sizeof(line), "generator bench, sub-pixel motion (the pan moving (12.5, 6.5) per pair): %zu of %zu blocks away "
		      "from the edges have a vector within 1 pixel of it; %s; the frame at t = 0.5 against the canvas moved by (6.25, "
		      "3.25): mean %.3f, largest %.1f", within, total, CutText(figures).c_str(), frame.mean, frame.largest);
	Line(line);
	Check(read && total > 0 && within * 10 >= total * 9, "with sub-pixel motion at least 9 of 10 blocks have a vector within 1 pixel "
							   "of the motion");
	Check(made && frame.mean <= 2.0, "with sub-pixel motion the frame at t = 0.5 is the picture moved by half the motion (mean at "
					 "most 2 levels)");
	Check(read && figures.noise <= kCleanNoiseMost, "with sub-pixel motion and no grain the pair's noise cost is at most " +
							 std::to_string(kCleanNoiseMost));
	// The same pair under letterbox bars: the noise cost comes from the picture's blocks, still that of a picture without grain.
	BenchFrame fa_bars, fb_bars;
	const bool bars_made = bench.upload(WithLetterbox(PanFrame(s.pan_canvas, 0, 0)), &fa_bars) &&
			       bench.upload(WithLetterbox(b), &fb_bars) && gen.computeMotion(fa_bars.srv.Get(), fb_bars.srv.Get(), 25);
	Check(bars_made, "the sub-pixel motion's pictures under letterbox bars are made and their fields computed");
	if (bars_made)
		CheckNoiseCost(gen, "sub-pixel motion (12.5, 6.5) under letterbox bars of " + std::to_string(kLetterboxRows) +
				    " rows", 0, kCleanNoiseMost, "with sub-pixel motion and no grain under letterbox bars the pair's noise cost is at "
				    "most " + std::to_string(kCleanNoiseMost));
}

// The noisy flat patch: 128 by 128 pixels of levels 100 to 104 (each channel its own pseudo-random level, a different pattern
// in B) at (kPatchX, kPatchY) of the pan's A, moving with the pan (at + (24, 12) in B). Inside it only noise can be matched, so
// the matching's own vectors scatter; the smoothing must give the blocks wholly inside the patch the pan's vector, in at least
// 9 of 10 of them. The matching's own vectors and the finished field are printed beside it.
constexpr int kPatchX = 1200;
constexpr int kPatchY = 600;
constexpr int kPatchSize = 128;

void PutNoise(std::vector<uint8_t> *frame, int x0, int y0, uint32_t seed)
{
	for (int y = 0; y < kPatchSize; ++y)
		for (int x = 0; x < kPatchSize; ++x) {
			uint8_t *p = &(*frame)[((size_t)(y0 + y) * kW + (size_t)(x0 + x)) * 4];
			for (uint32_t c = 0; c < 3; ++c)
				p[c] = (uint8_t)(100u + Hash(x, y, seed + c) % 5u);
		}
}

void CheckNoisyPatch(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	std::vector<uint8_t> b = PanFrame(s.pan_canvas, kPanX, kPanY);
	PutNoise(&a, kPatchX, kPatchY, 501);
	PutNoise(&b, kPatchX + kPanX, kPatchY + kPanY, 601);
	BenchFrame fa, fb;
	const bool uploaded = bench.upload(a, &fa) && bench.upload(b, &fb);
	Check(uploaded, "the noisy patch's pictures are made");
	if (!uploaded)
		return;
	std::vector<MotionVector> matched, smoothed, finished;
	uint32_t bw = 0, bh = 0;
	const bool read = gen.computeMotion(fa.srv.Get(), fb.srv.Get(), 11) &&
			  gen.readField(FrameGenerator::Field::ForwardMatched, &matched, &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::ForwardSmoothed, &smoothed, &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Forward, &finished, &bw, &bh);
	const std::function<bool(int, int)> no_skip;
	size_t total = 0;
	std::string other;
	const int bx0 = kPatchX / 8, bx1 = (kPatchX + kPatchSize) / 8, by0 = kPatchY / 8, by1 = (kPatchY + kPatchSize) / 8;
	const size_t as_matched = read ? CountVector(matched, bw, bx0, bx1, by0, by1, kPanX, kPanY, no_skip, &total, &other) : 0;
	const size_t as_finished = read ? CountVector(finished, bw, bx0, bx1, by0, by1, kPanX, kPanY, no_skip, &total, &other) : 0;
	const size_t as_smoothed = read ? CountVector(smoothed, bw, bx0, bx1, by0, by1, kPanX, kPanY, no_skip, &total, &other) : 0;
	char line[480];
	std::snprintf(line, sizeof(line), "generator bench, the noisy flat patch (128 by 128 pixels of levels 100 to 104, other noise "
		      "in B, moving with the pan): of the %zu blocks wholly inside it, %zu have (24, 12) as matched, %zu after the "
		      "smoothing%s, %zu in the finished field", total, as_matched, as_smoothed, other.c_str(), as_finished);
	Line(std::string(line) + "; " + NoiseText(gen));
	Check(read && total == (size_t)(kPatchSize / 8) * (kPatchSize / 8) && as_smoothed * 10 >= total * 9,
	      "the smoothing gives at least 9 of 10 blocks inside a noisy flat patch the pan's vector, (24, 12)");
}

// A measurement, printed and not judged: what the pan check leaves out. The vectors of the blocks in the right and bottom 8-block
// margins (where the pan's content goes out of the frame: no true match), after the smoothing and finished (after the
// forward-backward check), and the frame at t = 0.5 in the right and bottom 32-pixel strips against the expected panned
// picture. Then the blocks with no true match: A's whose content leaves the frame, B's whose content came in.
void MeasurePanMargins(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> out;
	std::vector<MotionVector> fields[2];
	uint32_t bw = 0, bh = 0;
	char line[600];
	const bool made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 9, 0.5f) && ReadOutput(bench, &out) &&
			  gen.readField(FrameGenerator::Field::ForwardSmoothed, &fields[0], &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Forward, &fields[1], &bw, &bh);
	if (!made) {
		Line("generator bench, the pan's margins (printed, not judged): the frame could not be made");
		return;
	}
	for (int f = 0; f < 2; ++f) {
		std::map<std::pair<int, int>, size_t> others;
		size_t total = 0, matching = 0;
		for (uint32_t by = 0; by < bh; ++by)
			for (uint32_t bx = 0; bx < bw; ++bx) {
				if (bx + 8 < bw && by + 8 < bh)
					continue; // not in the right or bottom margin
				const MotionVector &v = fields[f][(size_t)by * bw + bx];
				++total;
				if (v.x == kPanX && v.y == kPanY)
					++matching;
				else
					++others[{v.x, v.y}];
			}
		std::vector<std::pair<size_t, std::pair<int, int>>> common;
		for (const auto &o : others)
			common.push_back({o.second, o.first});
		std::sort(common.begin(), common.end(), [](const auto &l, const auto &r) { return l.first > r.first; });
		std::string top;
		for (size_t i = 0; i < common.size() && i < 5; ++i) {
			char text[64];
			std::snprintf(text, sizeof(text), "%s(%d, %d) x %zu", i ? ", " : "", common[i].second.first,
				      common[i].second.second, common[i].first);
			top += text;
		}
		std::snprintf(line, sizeof(line), "generator bench, the pan's right and bottom margins of 8 blocks, %s (printed, not "
			      "judged): %zu blocks, %zu have (24, 12), %zu have another vector (%zu different ones)%s%s", f == 0 ?
			      "after the smoothing" : "finished", total, matching, total - matching, others.size(),
			      common.empty() ? "" : "; the most common others: ", top.c_str());
		Line(line);
	}
	const std::vector<uint8_t> expected = PanFrame(s.pan_canvas, kPanX / 2, kPanY / 2);
	const int no_skip[4] = {0, 0, 0, 0};
	double right_mean = 0.0, bottom_mean = 0.0;
	int right_largest = 0, bottom_largest = 0;
	Difference(out, expected, (int)kW - 32, (int)kW, 0, (int)kH, no_skip, &right_mean, &right_largest);
	Difference(out, expected, 0, (int)kW, (int)kH - 32, (int)kH, no_skip, &bottom_mean, &bottom_largest);
	std::snprintf(line, sizeof(line), "generator bench, the pan at t = 0.500 against the background moved by (12, 6) in the right 32 "
		      "pixels: mean difference %.3f, largest %d of 255; in the bottom 32 pixels: mean %.3f, largest %d (printed, not "
		      "judged)", right_mean, right_largest, bottom_mean, bottom_largest);
	Line(line);
	// A's blocks whose content, moved by the pan's vector, ends outside the frame (wholly or in part), and B's blocks whose
	// content came from outside it.
	const int w = (int)kW, h = (int)kH;
	PrintNoMatchBlocks(gen, "the pan",
			   [&](int bx, int by) { return bx * 8 + 8 + kPanX > w || by * 8 + 8 + kPanY > h; },
			   [&](int bx, int by) { return bx * 8 - kPanX < 0 || by * 8 - kPanY < 0; }, kPanX, kPanY);
}

// The timing Task 6's figure uses: with setTiming on, frames give a graphics-card time above 0 and below 8 ms (the least of
// kTimedFrames frames, each made once the time of the one before it came back: other work on the card only makes a frame
// slower). Then, every time taken, frames made with the timing off begin no timestamp query (the generator's count of queries
// begun does not grow) and give no time, not even once it is on again (nothing measured before a switch is returned after
// it). Then the cost of one more frame from fields that are already made (what each extra Adaptive frame costs).
constexpr int kTimedFrames = 7;

void CheckFrameTiming(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	char line[640];
	const uint64_t begun_before = gen.timingQueriesBegun();
	gen.setTiming(true);
	bool made = true;
	std::vector<double> times;
	for (int f = 0; f < kTimedFrames; ++f) {
		made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f) && made;
		bench.context()->Flush();
		double frame_ms = -1.0;
		bool frame_taken = false;
		for (int i = 0; i < 2000 && !frame_taken; ++i) {
			frame_taken = gen.takeGpuTime(&frame_ms);
			if (!frame_taken)
				Sleep(1);
		}
		if (frame_taken)
			times.push_back(frame_ms);
	}
	const uint64_t begun_on = gen.timingQueriesBegun();
	std::sort(times.begin(), times.end());
	const bool taken = !times.empty();
	const double ms = taken ? times.front() : -1.0;
	// Every time of those frames taken: none comes back for 100 ms.
	double later = -1.0;
	for (ULONGLONG quiet = GetTickCount64(); GetTickCount64() - quiet < 100;) {
		if (gen.takeGpuTime(&later))
			quiet = GetTickCount64();
		Sleep(1);
	}
	gen.setTiming(false);
	const uint64_t begun_off_before = gen.timingQueriesBegun();
	for (int i = 0; i < 3; ++i)
		made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f) && made;
	const uint64_t begun_off = gen.timingQueriesBegun() - begun_off_before;
	bench.context()->Flush();
	Sleep(20);
	double after = -1.0;
	const bool taken_off = gen.takeGpuTime(&after);
	gen.setTiming(true);
	Sleep(20);
	const bool taken_back_on = gen.takeGpuTime(&after);
	gen.setTiming(false);
	std::snprintf(line, sizeof(line), "generator bench, the generator's own timing: on, %zu times came back of %d frames (the first "
		      "with its motion fields), min %.3f ms (median %.3f, max %.3f; the limit is 8 ms, judged on the minimum; %llu "
		      "timestamp queries begun for them); three frames with the timing off: %llu queries begun, %s while off, %s once "
		      "it is on again", times.size(), kTimedFrames, ms, taken ? times[times.size() / 2] : -1.0,
		      taken ? times.back() : -1.0, (unsigned long long)(begun_on - begun_before), (unsigned long long)begun_off,
		      taken_off ? "a time was returned" : "no time", taken_back_on ? "a time was returned" : "no time");
	Line(line);
	Check(made && taken && ms > 0.0 && ms < 8.0, "with its timing on, the generator gives a graphics-card time above 0 and below 8 ms");
	Check(made && begun_on > begun_before && begun_off == 0,
	      "with its timing on the generator begins timestamp queries, and with it off (after it was on) it begins none");
	Check(made && !taken_off && !taken_back_on,
	      "frames made with the generator's timing off give no time, while it is off nor once it is on again");
	// One frame from reused fields: the fields are not computed, so this is the warp and the two splats at t. The set is only
	// about 4 ms of light work, and the checks before it leave the card idle (and its clock down) for about 140 ms, so the card
	// is first given about 20 ms of the generator's work (pairs with their fields, back to back; the last pair is key 7's, so
	// that the timed frames reuse its fields).
	for (int i = 0; i < 6; ++i)
		made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), i == 5 ? 7 : 0, 0.5f) && made;
	const GenBench::Timing frame = bench.timedRuns([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f); }, 1.0);
	std::snprintf(line, sizeof(line), "generator bench, one frame at t from fields already made: min %.3f ms (median %.3f, max "
		      "%.3f of %zu) on the graphics card (the limit is 1 ms, judged on the minimum)", frame.min, frame.median, frame.max,
		      frame.runs);
	Line(line);
	Check(frame.min >= 0.0 && frame.min <= 1.0,
	      "one frame at t from fields already made takes at most 1 ms of graphics-card time (the least of the runs)");
}

// The generator's cost on content dense with motion edges (the costly paths the other timed scenes leave idle: a block that
// straddles two motions gives each of its pixels a vector of its own, cs_layers, and the frame looks for the other motion,
// cs_warp): in every cell of 32 by 32 pixels a square of 12 to 16 pixels with a pattern of its own, moving by a whole-pixel
// vector of its own within 20 pixels each way, over the pan's background moving (kMovingBgX, kMovingBgY) per pair. The
// blocks of A that straddle two motions are counted from the pictures (pixels of two vectors in one block); both motion
// fields and one frame are timed (timedRuns) and judged on the least against the output stage's 8 ms per made frame.
struct DenseSquare {
	int x, y, size;   // in A
	int vx, vy;       // its motion per pair
	int tx, ty;       // where its pattern is taken from in the squares' texture
};
constexpr int kDenseCell = 32;
constexpr int kDenseReach = 20;
constexpr uint32_t kDenseTexture = 512;

std::vector<DenseSquare> DenseSquares()
{
	std::vector<DenseSquare> squares;
	for (int cy = 0; cy * kDenseCell < (int)kH; ++cy)
		for (int cx = 0; cx * kDenseCell < (int)kW; ++cx) {
			const uint32_t h = Hash(cx, cy, 707);
			const uint32_t g = Hash(cy, cx, 709);
			DenseSquare q;
			q.size = 12 + (int)(h % 5u);
			q.x = cx * kDenseCell + (int)((h >> 4) % 9u);
			q.y = cy * kDenseCell + (int)((h >> 8) % 9u);
			q.vx = (int)((h >> 12) % (2u * kDenseReach + 1u)) - kDenseReach;
			q.vy = (int)((h >> 20) % (2u * kDenseReach + 1u)) - kDenseReach;
			q.tx = (int)(g % (kDenseTexture - 16u));
			q.ty = (int)((g >> 12) % (kDenseTexture - 16u));
			squares.push_back(q);
		}
	return squares;
}

void CheckEdgeDenseTiming(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	std::vector<uint8_t> b = PanFrame(s.pan_canvas, kMovingBgX, kMovingBgY);
	const std::vector<uint8_t> texture = PatternCanvas(kDenseTexture, kDenseTexture, 611, 20.0, 210.0);
	// Each pixel of A's motion, as a key of its vector (the background's unless a square covers it).
	auto key = [](int vx, int vy) { return (vx + 64) * 256 + (vy + 64); };
	std::vector<int> motion((size_t)kW * kH, key(kMovingBgX, kMovingBgY));
	const std::vector<DenseSquare> squares = DenseSquares();
	for (const DenseSquare &q : squares)
		for (int y = 0; y < q.size; ++y)
			for (int x = 0; x < q.size; ++x) {
				const uint8_t *p = &texture[((size_t)(q.ty + y) * kDenseTexture + (size_t)(q.tx + x)) * 4];
				const int ax = q.x + x, ay = q.y + y, bx = ax + q.vx, by = ay + q.vy;
				if (ax < (int)kW && ay < (int)kH) {
					std::memcpy(&a[((size_t)ay * kW + (size_t)ax) * 4], p, 4);
					motion[(size_t)ay * kW + (size_t)ax] = key(q.vx, q.vy);
				}
				if (bx >= 0 && by >= 0 && bx < (int)kW && by < (int)kH)
					std::memcpy(&b[((size_t)by * kW + (size_t)bx) * 4], p, 4);
			}
	size_t blocks = 0, straddling = 0;
	for (uint32_t by = 0; by < kH / 8; ++by)
		for (uint32_t bx = 0; bx < kW / 8; ++bx) {
			++blocks;
			const int first = motion[(size_t)by * 8 * kW + (size_t)bx * 8];
			bool two = false;
			for (uint32_t y = by * 8; y < by * 8 + 8 && !two; ++y)
				for (uint32_t x = bx * 8; x < bx * 8 + 8 && !two; ++x)
					two = motion[(size_t)y * kW + x] != first;
			straddling += two ? 1 : 0;
		}
	BenchFrame fa, fb;
	const bool uploaded = bench.upload(a, &fa) && bench.upload(b, &fb);
	Check(uploaded, "the edge-dense scene's pictures are made");
	if (!uploaded)
		return;
	const GenBench::Timing ms = bench.timedRuns([&] { gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 0, 0.5f); }, 8.0);
	char line[640];
	std::snprintf(line, sizeof(line), "generator bench, content dense with motion edges (%zu squares of 12 to 16 pixels, one in "
		      "every cell of %d by %d, each with its own pattern and vector within %d pixels each way, over a background moving "
		      "(%d, %d)): %zu of A's %zu blocks straddle two motions; both motion fields and one frame: min %.3f ms (median "
		      "%.3f, max %.3f of %zu) on the graphics card (the limit is the output stage's 8 ms per made frame, judged on the "
		      "minimum)", squares.size(), kDenseCell, kDenseCell, kDenseReach, kMovingBgX, kMovingBgY, straddling, blocks,
		      ms.min, ms.median, ms.max, ms.runs);
	Line(line);
	Check(ms.min >= 0.0 && ms.min <= 8.0, "on content dense with motion edges both motion fields and one frame of a 1920x1080 "
					     "pair take at most 8 ms of graphics-card time (the least of the runs)");
}

// Periodic content (a tile map): a tile of 8 by 8 pixels of four flat colours drawn larger (nearest), so that the picture
// repeats every `period` pixels each way, scrolling right for kPeriodicPairs pairs. Scrolled by more than half the period,
// the alias of the motion nearest zero matches as well as the motion itself, and the previous pair's vector (the temporal
// prediction) keeps the motion. Two scenes: the tile drawn 4.5 times larger (a period of 36 pixels: 240 lines shown at 1080)
// scrolling 24 pixels per pair; and drawn 4 times larger (32 pixels, which the smallest level, 8 times smaller, sees as a
// whole 4 pixels, so that its alias is a whole vector there too) scrolling 8, 16, 24 and 24 pixels per pair, as a scroll
// that gathers speed. From the second pair on, at least 9 of 10 blocks away from the edges have the motion and the frame at
// t = 1/2 away from the edges is within a mean of 2 levels of the tiles moved by half of it; the first pair has no pair
// before it (as the first pair of every scene), and its result is printed.
constexpr int kPeriodicPairs = 4;

// The tiles of a picture repeating every `period` pixels (8 tile pixels), moved `shift` pixels right.
std::vector<uint8_t> TileFrame(int shift, int period)
{
	static const uint8_t kColours[4][3] = {{96, 32, 24}, {48, 64, 200}, {120, 220, 240}, {72, 160, 40}}; // B, G, R
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t x = 0; x < kW; ++x) {
			const int tx = (((int)x - shift) % period + period) % period;
			const int ty = (int)y % period;
			// The tile's pixel under it: pixel k covers [k period / 8, (k + 1) period / 8) of the period.
			const uint8_t *c = kColours[Hash(tx * 8 / period, ty * 8 / period, 919) % 4u];
			uint8_t *p = &out[((size_t)y * kW + x) * 4];
			p[0] = c[0];
			p[1] = c[1];
			p[2] = c[2];
			p[3] = 255;
		}
	return out;
}

void CheckPeriodicScroll(GenBench &bench, const char *scene, int period, const int (&steps)[kPeriodicPairs], uint64_t first_key)
{
	FrameGenerator &gen = bench.generator();
	BenchFrame frames[kPeriodicPairs + 1];
	int positions[kPeriodicPairs + 1] = {0};
	for (int k = 1; k <= kPeriodicPairs; ++k)
		positions[k] = positions[k - 1] + steps[k - 1];
	bool uploaded = true;
	for (int k = 0; k <= kPeriodicPairs && uploaded; ++k)
		uploaded = bench.upload(TileFrame(positions[k], period), &frames[k]);
	Check(uploaded, std::string("the pictures of ") + scene + " are made");
	if (!uploaded)
		return;
	const int no_skip[4] = {0, 0, 0, 0};
	const std::function<bool(int, int)> no_block_skip;
	for (int p = 1; p <= kPeriodicPairs; ++p) {
		const int step = steps[p - 1];
		std::vector<MotionVector> field;
		std::vector<uint8_t> out;
		uint32_t bw = 0, bh = 0;
		const bool made = gen.makeFrame(frames[p - 1].srv.Get(), frames[p].srv.Get(),
						  FrameGenerator::PairKey(first_key + (uint64_t)p - 1, first_key + (uint64_t)p), 0.5f) &&
				  gen.readMotion(&field, &bw, &bh) && ReadOutput(bench, &out);
		size_t total = 0, alias = 0, within = 0;
		std::string other;
		if (made) {
			within = CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, step, 0, no_block_skip, &total, &other);
			size_t ignored = 0;
			std::string ignored_text;
			alias = CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, step - period, 0, no_block_skip, &ignored,
					    &ignored_text);
		}
		double mean = 256.0;
		int largest = 256;
		if (made)
			Difference(out, TileFrame(positions[p - 1] + step / 2, period), 64, (int)kW - 64, 64, (int)kH - 64, no_skip, &mean,
				   &largest);
		char line[720];
		std::snprintf(line, sizeof(line), "generator bench, %s, pair %d of %d, scrolling (%d, 0)%s: %zu of %zu blocks away from the "
			      "edges have (%d, 0), %zu its alias (%d, 0)%s; the frame at t = 0.5 against the tiles moved by %d: mean %.3f, "
			      "largest %d of 255", scene, p, kPeriodicPairs, step, p == 1 ? " (no pair before it: printed, not judged)" : "",
			      within, total, step, alias, step - period, other.c_str(), step / 2, mean, largest);
		Line(line);
		if (p == 1)
			continue;
		char what[320];
		std::snprintf(what, sizeof(what), "%s, pair %d: at least 9 of 10 blocks have the motion (the previous pair's vector keeps "
			      "it from the alias nearer zero)", scene, p);
		Check(made && total > 0 && within * 10 >= total * 9, what);
		std::snprintf(what, sizeof(what), "%s, pair %d: the frame at t = 0.5 is the tiles moved by half the motion (mean at most "
			      "2 levels)", scene, p);
		Check(made && mean <= 2.0, what);
	}
}

void CheckPeriodicScrolls(GenBench &bench)
{
	const int steady[kPeriodicPairs] = {24, 24, 24, 24};
	CheckPeriodicScroll(bench, "periodic content (a tile of 8 by 8 flat-coloured pixels drawn 4.5 times larger, repeating every "
			    "36 pixels) scrolling 24 pixels per pair", 36, steady, 60);
	const int faster[kPeriodicPairs] = {8, 16, 24, 24};
	CheckPeriodicScroll(bench, "periodic content (the tile drawn 4 times larger, repeating every 32 pixels) scrolling 8, 16, "
			    "24 and 24 pixels per pair", 32, faster, 65);
}

// The temporal prediction follows frames, not texture views: on the stage a presenter's slot is refilled with another frame,
// so a pair whose A is the view the previous pair's B was is not always the next pair. The scene is the periodic one that
// gathers speed (the tile drawn 4 times larger, repeating every 32 pixels, scrolling 8, 16 and 24 pixels: without the
// previous pair's vector the last pair takes the alias (-8, 0) for its motion). The last pair (f2, f3) is made after nothing
// (the field without a prediction), after the pairs (f0, f1) and (f1, f2) (consecutive: its field is another one, the control
// that the prediction shows), after the same pairs but with an A of another frame id on the same view (a refilled slot: the
// field without a prediction), after a scene cut (X, f2) (the cut pair's field is not used), and after the previous pair was
// forgotten (Adaptive stopped).
bool SameField(const std::vector<MotionVector> &a, const std::vector<MotionVector> &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].sad != b[i].sad)
			return false;
	return true;
}

std::vector<uint8_t> PixelArtFrame(int shift); // below

void CheckTemporalFollows(GenBench &bench)
{
	FrameGenerator &gen = bench.generator();
	constexpr int kPeriod = 32;
	constexpr int kStep = 24;
	constexpr int kPositions[4] = {0, 8, 24, 48};
	BenchFrame f[4], cut_x;
	bool uploaded = bench.upload(PixelArtFrame(0), &cut_x);
	for (int k = 0; k < 4 && uploaded; ++k)
		uploaded = bench.upload(TileFrame(kPositions[k], kPeriod), &f[k]);
	Check(uploaded, "the pictures of the temporal prediction's pairs are made");
	if (!uploaded)
		return;
	uint32_t bw = 0, bh = 0;
	// The pair (f2, f3), its A's frame id `a_id`, after `before` (0: nothing, 1: the pairs (f0, f1) and (f1, f2), 2: the cut
	// pair (X, f2)) and forgetPair() when `forget`: its field into *field, and into *with the blocks away from the edges that
	// have the motion.
	auto last = [&](int before, uint64_t a_id, bool forget, std::vector<MotionVector> *field, size_t *with) {
		gen.forgetPair();
		bool ok = true;
		if (before == 1)
			ok = gen.computeMotion(f[0].srv.Get(), f[1].srv.Get(), FrameGenerator::PairKey(1, 2)) &&
			     gen.computeMotion(f[1].srv.Get(), f[2].srv.Get(), FrameGenerator::PairKey(2, 3));
		else if (before == 2)
			ok = gen.computeMotion(cut_x.srv.Get(), f[2].srv.Get(), FrameGenerator::PairKey(5, 3));
		if (forget)
			gen.forgetPair();
		ok = ok && gen.computeMotion(f[2].srv.Get(), f[3].srv.Get(), FrameGenerator::PairKey(a_id, 4)) &&
		     gen.readMotion(field, &bw, &bh);
		size_t total = 0;
		std::string other;
		*with = ok ? CountVector(*field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kStep, 0, std::function<bool(int, int)>(), &total, &other)
			   : 0;
		return ok;
	};
	std::vector<MotionVector> none, consecutive, stale, after_cut, after_forget;
	size_t with_none = 0, with_consecutive = 0, with_stale = 0, with_cut = 0, with_forget = 0;
	// The A ids: 900 (no pair before it), 3 (the frame the pair before it ended at), 9 (another frame on the same view).
	const bool ok = last(0, 900, false, &none, &with_none) && last(1, 3, false, &consecutive, &with_consecutive) &&
			last(1, 9, false, &stale, &with_stale) && last(2, 3, false, &after_cut, &with_cut) &&
			last(1, 3, true, &after_forget, &with_forget);
	char line[720];
	std::snprintf(line, sizeof(line), "generator bench, the temporal prediction follows frames: in the pair (f2, f3) the blocks away "
		      "from the edges with (%d, 0) are, after no pair %zu, after the consecutive pairs %zu, after pairs of which the last "
		      "B is the same view but another frame %zu, after a scene cut %zu, after the pair was forgotten %zu; the field of "
		      "each against the one after no pair: the consecutive %s, the same-view %s, the cut %s, the forgotten %s", kStep,
		      with_none, with_consecutive, with_stale, with_cut, with_forget, SameField(consecutive, none) ? "the same" : "another",
		      SameField(stale, none) ? "the same" : "another", SameField(after_cut, none) ? "the same" : "another",
		      SameField(after_forget, none) ? "the same" : "another");
	Line(line);
	Check(ok && !consecutive.empty() && !SameField(consecutive, none),
	      "the temporal prediction shows: the field of a pair that follows another differs from the one after no pair (the control "
	      "of the lines below)");
	Check(ok && SameField(stale, none),
	      "a pair whose A is the view the previous pair's B was but another frame (a refilled slot) has no prediction: its field is "
	      "the one after no pair");
	Check(ok && SameField(after_cut, none),
	      "a pair after a scene cut has no prediction: its field is the one after no pair");
	Check(ok && SameField(after_forget, none),
	      "a pair after the previous pair was forgotten (Adaptive stopped) has no prediction: its field is the one after no pair");
}

// Printed, not judged: pixel art drawn 4.5 times larger (nearest; flat colours with hard edges), moving 2 of its pixels (9
// pixels of the frame) right per pair. The pair's noise cost (a mostly flat clean picture can read a cost too high for it),
// the blocks away from the edges with (9, 0), and the frame at t = 1/2 against A moved by 4.5 pixels (bilinear: the picture
// between its two neighbouring pixels at the half pixel).
constexpr int kArtStep = 9;

// The pixel art moved `shift` pixels of the frame right: its own pixels in five flat colours, from a value noise 6 of its
// pixels wide.
std::vector<uint8_t> PixelArtFrame(int shift)
{
	static const uint8_t kColours[5][3] = {{40, 24, 16}, {60, 120, 200}, {200, 180, 90}, {70, 150, 60}, {230, 230, 240}};
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t x = 0; x < kW; ++x) {
			const int sx = (int)std::floor(((double)x - shift) / 4.5);
			const int sy = (int)std::floor((double)y / 4.5);
			const double v = ValueNoise(sx / 6.0, sy / 6.0, 931);
			const uint8_t *c = kColours[std::min(4, (int)(v * 5.0))];
			uint8_t *p = &out[((size_t)y * kW + x) * 4];
			p[0] = c[0];
			p[1] = c[1];
			p[2] = c[2];
			p[3] = 255;
		}
	return out;
}

void PrintPixelArt(GenBench &bench)
{
	FrameGenerator &gen = bench.generator();
	const std::vector<uint8_t> a = PixelArtFrame(0);
	BenchFrame fa, fb;
	std::vector<MotionVector> field;
	std::vector<uint8_t> out;
	uint32_t bw = 0, bh = 0;
	FrameGenerator::CheckFigures figures;
	const bool made = bench.upload(a, &fa) && bench.upload(PixelArtFrame(kArtStep), &fb) &&
			  gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 70, 0.5f) && gen.readMotion(&field, &bw, &bh) &&
			  gen.readCheckFigures(&figures) && ReadOutput(bench, &out);
	char line[600];
	if (!made) {
		Line("generator bench, pixel art (printed, not judged): the frame could not be made");
		return;
	}
	size_t total = 0;
	std::string other;
	const size_t within = CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kArtStep, 0, std::function<bool(int, int)>(),
					  &total, &other);
	const RegionFigures frame =
		Region(out, [](double cx, double cy) { return cx >= 64.0 && cx < kW - 64.0 && cy >= 64.0 && cy < kH - 64.0; },
		       [&](int x, int y, int c) { return SampleBilinear(a, x + 0.5 - kArtStep / 2.0, y + 0.5, c); });
	std::snprintf(line, sizeof(line), "generator bench, pixel art drawn 4.5 times larger (nearest, five flat colours) moving 2 of "
		      "its pixels (%d, 0) per pair (printed, not judged): the pair's noise cost %u; %zu of %zu blocks away from the edges "
		      "have (%d, 0)%s; the frame at t = 0.5 against A moved by %.1f pixels (bilinear): mean %.3f, largest %.1f",
		      kArtStep, figures.noise, within, total, kArtStep, other.c_str(), kArtStep / 2.0, frame.mean, frame.largest);
	Line(line);
}

// A frame whose height is not a whole number of blocks: the pan's picture at 1600x900 (the last block row has 4 rows of
// pixels) moving (24, 0) per pair. The last block row (8 blocks left out at each side) has (24, 0) in the forward field and
// (-24, 0) in the backward field, consistent in both, and the frame at t = 1/2 in the bottom 8 rows (64 pixels left out at
// each side) is within a mean of 1 level of the picture moved by (12, 0). The generator is sized back to 1920x1080 after it.
constexpr uint32_t kOddW = 1600;
constexpr uint32_t kOddH = 900;

void CheckOddHeight(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::string error;
	BenchFrame fa, fb;
	const std::vector<uint8_t> a = ShiftedFrame(s.pan_canvas, kCanvasW, kCanvasH, 32.0, 16.0, 0.0, 0.0, kOddW, kOddH);
	const std::vector<uint8_t> b = ShiftedFrame(s.pan_canvas, kCanvasW, kCanvasH, 32.0, 16.0, kPanX, 0.0, kOddW, kOddH);
	const std::vector<uint8_t> half = ShiftedFrame(s.pan_canvas, kCanvasW, kCanvasH, 32.0, 16.0, kPanX / 2, 0.0, kOddW, kOddH);
	std::vector<MotionVector> forward, backward;
	uint32_t bw = 0, bh = 0;
	std::vector<uint8_t> out;
	uint32_t w = 0, h = 0;
	const bool read = gen.resize(kOddW, kOddH, &error) && bench.upload(a, &fa, kOddW, kOddH) && bench.upload(b, &fb, kOddW, kOddH) &&
			  gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 19, 0.5f) &&
			  ReadTexture(bench.device(), bench.context(), gen.outputTexture(), &out, &w, &h) && w == kOddW && h == kOddH &&
			  gen.readField(FrameGenerator::Field::Forward, &forward, &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Backward, &backward, &bw, &bh);
	size_t total = 0, right = 0;
	for (uint32_t bx = 8; read && bh > 0 && bx + 8 < bw; ++bx) {
		const MotionVector &f = forward[(size_t)(bh - 1) * bw + bx];
		const MotionVector &k = backward[(size_t)(bh - 1) * bw + bx];
		++total;
		right += (f.x == kPanX && f.y == 0 && f.check == MotionVector::kConsistent && k.x == -kPanX && k.y == 0 &&
			  k.check == MotionVector::kConsistent) ? 1 : 0;
	}
	double sum = 0.0;
	size_t count = 0;
	for (uint32_t y = kOddH - 8; read && y < kOddH; ++y)
		for (uint32_t x = 64; x < kOddW - 64; ++x)
			for (size_t c = 0; c < 3; ++c) {
				const size_t i = ((size_t)y * kOddW + x) * 4;
				// The output is red, green, blue; the pictures blue, green, red.
				sum += std::abs((int)out[i + 2 - c] - (int)half[i + c]);
				++count;
			}
	const double mean = count ? sum / (double)count : 256.0;
	char line[400];
	std::snprintf(line, sizeof(line), "generator bench, a 1600x900 frame (the last block row 4 pixels high) moving (24, 0): field %ux%u "
		      "blocks; of the last row's %zu blocks away from the sides %zu have (24, 0) and (-24, 0), consistent in both fields; "
		      "the bottom 8 rows at t = 0.5 against the picture moved by (12, 0): mean %.3f", bw, bh, total, right, mean);
	Line(std::string(line) + "; " + NoiseText(gen));
	Check(read && bh == (kOddH + 7) / 8 && total > 0 && right == total,
	      "a frame whose height is not a whole number of blocks: the last block row is matched and consistent in both fields");
	Check(read && mean <= 1.0, "a frame whose height is not a whole number of blocks: its bottom rows move with the picture at t = 0.5");
	const bool back = gen.resize(kW, kH, &error);
	Check(back, "the generator is sized back to 1920x1080");
}

// The two small objects: the vector of every block wholly inside the object in A, then the object's left and right edges in
// its middle row of the frame at t = 0.5 (the object is then 12 pixels on). The vectors of every block the object touches are
// printed ('*': wholly inside the object).
void CheckSmallObjects(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	char line[1200];
	char what[240];
	for (int i = 0; i < 2; ++i) {
		const SmallObject &o = kSmallObjects[i];
		std::vector<MotionVector> field;
		uint32_t bw = 0, bh = 0;
		const bool read = gen.computeMotion(s.small_a[i].srv.Get(), s.small_b[i].srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
		const int bx0 = o.x / 8, bx1 = (o.x + o.size + 7) / 8; // the blocks the object touches
		const int by0 = o.y / 8, by1 = (o.y + o.size + 7) / 8;
		size_t inside = 0, moved = 0;
		std::string vectors;
		for (int by = by0; by < by1 && read; ++by) {
			vectors += by == by0 ? " " : " / ";
			for (int bx = bx0; bx < bx1; ++bx) {
				const MotionVector &v = field[(size_t)by * bw + (size_t)bx];
				const bool whole = bx * 8 >= o.x && (bx + 1) * 8 <= o.x + o.size && by * 8 >= o.y && (by + 1) * 8 <= o.y + o.size;
				if (whole) {
					++inside;
					moved += (v.x == kSmallStep && v.y == 0) ? 1 : 0;
				}
				char text[48];
				std::snprintf(text, sizeof(text), "%s(%d, %d)%s", bx == bx0 ? "" : " ", v.x, v.y, whole ? "*" : "");
				vectors += text;
			}
		}
		std::snprintf(line, sizeof(line), "generator bench, motion of the %d by %d pixel object at (%d, %d) (24 pixels right per pair, "
			      "background still): %zu of %zu blocks wholly inside it have (24, 0); the vectors of the blocks it touches, "
			      "block rows %d to %d, columns %d to %d:%s", o.size, o.size, o.x, o.y, moved, inside, by0, by1 - 1, bx0, bx1 - 1,
			      vectors.c_str());
		Line(std::string(line) + "; " + NoiseText(gen));
		std::snprintf(what, sizeof(what), "the motion field gives every block wholly inside the moving %d by %d pixel object its vector, (24, 0)",
			      o.size, o.size);
		Check(read && inside == 4 && moved == inside, what);

		// The frame at t = 0.5: the object's edges in its middle row, searched within 40 pixels of the object so that the
		// background's own texture (below the level) cannot be taken for an edge.
		std::vector<uint8_t> out;
		const bool made = gen.makeFrame(s.small_a[i].srv.Get(), s.small_b[i].srv.Get(), 5 + (uint64_t)i, 0.5f) && ReadOutput(bench, &out);
		double left = -1.0, right = -1.0;
		if (made) {
			const int from = o.x - 40;
			const uint32_t width = (uint32_t)(o.size + kSmallStep + 80);
			const uint8_t *row = &out[((size_t)(o.y + o.size / 2) * kW + (size_t)from) * 4];
			left = RisingEdge(row, width, 1, kBarLevel);
			right = FallingEdge(row, width, 1, kBarLevel, left);
			left += left < 0.0 ? 0.0 : from;
			right += right < 0.0 ? 0.0 : from;
		}
		const double want_left = o.x + kSmallStep * 0.5;
		const double want_right = want_left + o.size;
		std::snprintf(line, sizeof(line), "generator bench, the %d by %d pixel object at t = 0.5: edges at %.2f and %.2f, its place %.2f and %.2f",
			      o.size, o.size, left, right, want_left, want_right);
		Line(line);
		std::snprintf(what, sizeof(what), "the moving %d by %d pixel object is at its place at t = 0.5, within 1 pixel at both edges",
			      o.size, o.size);
		Check(made && left >= 0.0 && right >= 0.0 && std::fabs(left - want_left) <= 1.0 && std::fabs(right - want_right) <= 1.0, what);
	}
}

void CheckMotionField(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const std::function<bool(int, int)> no_skip;
	std::vector<MotionVector> field;
	uint32_t bw = 0, bh = 0;
	size_t total = 0;
	std::string other;
	char line[400];

	// The bar: the blocks wholly inside A's bar (x 603 to 666, rows 500 to 899) move with it.
	const bool bar_read = gen.computeMotion(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t bar_moved = bar_read ? CountVector(field, bw, 76, 83, 63, 112, kBarStep, 0, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the bar (24 pixels right per pair): %zu of %zu blocks inside "
		      "the bar have (24, 0)%s; field %ux%u blocks", bar_moved, total, other.c_str(), bw, bh);
	Line(std::string(line) + "; " + NoiseText(gen));
	Check(bar_read && bw == 240 && bh == 135 && total == 7 * 49 && bar_moved == total,
	      "the motion field gives every block inside the moving bar the bar's vector, (24, 0)");

	// The pan: every block away from the frame's edges (where new content comes in) moves as the background does.
	const bool pan_read = gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t pan_moved =
		pan_read ? CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kPanX, kPanY, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the pan (24 right, 12 down per pair): %zu of %zu blocks "
		      "away from the edges have (24, 12)%s", pan_moved, total, other.c_str());
	Line(line);
	Check(pan_read && total > 0 && pan_moved == total, "the motion field gives the panning background its vector, (24, 12), in every block away from the edges");
	uint32_t poor = 0, blocks = 0;
	const bool cut_read = pan_read && gen.readCutFigures(&poor, &blocks);
	FrameGenerator::CheckFigures pan_figures;
	const bool pan_figures_read = pan_read && gen.readCheckFigures(&pan_figures);
	std::snprintf(line, sizeof(line), "generator bench, the pan's blocks that match badly after the check's repair (with the pair's "
		      "noise cost %u: a mean-removed sum above %u, or above %u (or %.2f times the noise cost when that is more) and "
		      "above %.2f of the block's own variation): %u of %u", pan_figures_read ? pan_figures.noise : 0u,
		      GeneratorSetting::kCutBlockSad, GeneratorSetting::kPoorFloor, (double)GeneratorSetting::kNoiseFactor,
		      (double)GeneratorSetting::kPoorFraction, poor, blocks);
	Line(line);
	Check(cut_read && blocks == 240u * 135u && poor * 10u < blocks,
	      "fewer than a tenth of the pan's blocks match badly after the check's repair (no scene cut)");

	// The still box on the pan: the blocks inside the box (one block in from its edges, where the 3 by 3 smoothing reaches the
	// pan) stay; every block of the background that has a true match moves (the predicate below leaves out the blocks that
	// have none: those that overlap the box in A, or that the box covers in B).
	const bool box_read = gen.computeMotion(s.box_a.srv.Get(), s.box_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t box_still = box_read ? CountVector(field, bw, 106, 134, 59, 76, 0, 0, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the still box on the pan: %zu of %zu blocks inside the box "
		      "have (0, 0)%s", box_still, total, other.c_str());
	Line(std::string(line) + "; " + NoiseText(gen));
	Check(box_read && total == 28 * 17 && box_still == total, "the motion field gives the still box zero motion");
	// A block of A has no true match when its 8 by 8 area overlaps the box in A (it is the box's, or partly), or when that area
	// moved by the background's vector overlaps the box in B (the box covers where the background would have gone): the
	// blocks left out here are those, found from the box's rectangle and the pan's vector.
	auto overlaps_box = [](int x, int y) { // the 8 by 8 area at (x, y) and the box
		return x < kBoxX + kBoxW && x + 8 > kBoxX && y < kBoxY + kBoxH && y + 8 > kBoxY;
	};
	const std::function<bool(int, int)> around_box = [&](int bx, int by) {
		return overlaps_box(bx * 8, by * 8) || overlaps_box(bx * 8 + kPanX, by * 8 + kPanY);
	};
	const size_t box_pan = box_read ? CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kPanX, kPanY, around_box, &total, &other) : 0;
	const size_t skipped = (size_t)((int)bw - 16) * (size_t)((int)bh - 16) - total;
	std::snprintf(line, sizeof(line), "generator bench, the background around the still box: %zu of %zu blocks have (24, 12)%s "
		      "(%zu blocks left out: those whose area overlaps the box in A or, moved by (24, 12), in B)",
		      box_pan, total, other.c_str(), skipped);
	Line(line);
	Check(box_read && total > 0 && box_pan == total, "beside the still box the background keeps its own vector, (24, 12)");

	// The time of the two motion fields of a pair at 1920x1080, forward and backward with their check (the pan: every block
	// has texture).
	const GenBench::Timing ms = bench.timedRuns([&] { gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0); }, 3.0);
	std::snprintf(line, sizeof(line), "generator bench, both motion fields of a 1920x1080 pair (A to B and B to A, with their "
		      "check): min %.3f ms (median %.3f, max %.3f of %zu) on the graphics card (the limit is 3 ms, judged on the minimum)",
		      ms.min, ms.median, ms.max, ms.runs);
	Line(line);
	Check(ms.min >= 0.0 && ms.min <= 3.0,
	      "both motion fields of a 1920x1080 pair take at most 3 ms of graphics-card time (the least of the runs)");
}

// A copy of a kW x kH picture with the w x h rectangle at (x, y) brightened by `add` in blue, green and red (at most 255).
std::vector<uint8_t> Brightened(std::vector<uint8_t> picture, int x, int y, int w, int h, int add)
{
	for (int py = y; py < y + h; ++py)
		for (int px = x; px < x + w; ++px)
			for (int c = 0; c < 3; ++c) {
				uint8_t &v = picture[((size_t)py * kW + (size_t)px) * 4 + (size_t)c];
				v = (uint8_t)std::min(255, (int)v + add);
			}
	return picture;
}

// A copy with one level of noise on every pixel: blue, green and red each 1 up or down, by a fixed pattern.
std::vector<uint8_t> Noisy(std::vector<uint8_t> picture)
{
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t x = 0; x < kW; ++x)
			for (uint32_t c = 0; c < 3; ++c) {
				uint8_t &v = picture[((size_t)y * kW + x) * 4 + c];
				const bool up = (Hash((int)x, (int)y, 900u + c) & 1u) != 0;
				v = (uint8_t)(up ? std::min(255, v + 1) : std::max(0, v - 1));
			}
	return picture;
}

constexpr uint32_t kAdaptiveW = 1280;
constexpr uint32_t kAdaptiveH = 720;
constexpr uint32_t kGameStep = 24; // the bar's step per game frame
constexpr int kProbeRow = 540;     // a row through the pattern's bar (it fills the lower half)

// What the records of one scenario show.
struct AdaptiveFigures {
	uint64_t presents = 0;
	uint64_t made = 0;
	uint64_t real = 0;
	uint64_t held = 0;    // presents of the same picture as the one before
	uint64_t hitches = 0;
	uint64_t checked = 0; // presents whose bar was compared with its place
	double worst = 0.0;   // the largest distance from that place, pixels
	// The timing: consecutive presents' frame times and, where display timing saw both, their screen times, against one
	// refresh (the largest difference, ms).
	uint64_t frame_pairs = 0;
	uint64_t frame_off = 0;   // frame-time intervals more than 0.5 ms from a whole number of refreshes
	uint64_t frame_multi = 0; // frame-time intervals of two refreshes or more (the swap chain signalled a refresh late)
	double worst_frame_ms = 0.0; // the largest distance of a frame-time interval from a whole number of refreshes
	double late_max_ms = 0.0;    // the latest the output thread woke for a refresh (the wake minus the refresh time)
	uint64_t screen_pairs = 0;
	uint64_t screen_off = 0;
	double worst_screen_ms = 0.0;
	uint64_t screen_counted = 0; // the screen intervals the stage counted as the screen times arrived (the live check's count)
	// The steps: consecutive new pictures whose bar step was compared with the step their two moments call for.
	uint64_t steps = 0;
	double worst_step = 0.0;
	double delay_before_hitch_ms = -1.0; // D at the last present before the first hitch
	double delay_after_hitch_ms = -1.0;  // the largest D from the first hitch on
	double longest_wait_ms = -1.0;       // the longest wait a new frame's arrival made for D (the hitch's, in its scenario)
	double median_wait_ms = -1.0;        // the median of those waits: the game's regular wait
	uint64_t moment_back = 0;            // presents whose moment is before the previous present's (never expected)
	uint64_t hitches_real = 0;           // presents of a hitch that showed a real frame as it is (the last picture held)
	// What the output thread pays per captured picture: the time acquire() took (the copy out of the ring and the start of
	// the comparison with the previous picture, which is not waited for).
	std::size_t acquires = 0;
	double acquire_median_ms = 0.0;
	double acquire_max_ms = 0.0;
	// Repeat results not back yet at a present: the most, and the presents with at least one.
	uint32_t pending_max = 0;
	uint64_t pending_presents = 0;
};

// The figures of one scenario's records (refresh_ms: one monitor refresh).
//
// The bar's place for a present: its pair's bar positions (the kept frames' records, by capture time) mixed by the present's
// t. The bar's step from one new picture to the next is compared with the step the two moments shown call for: the bar at
// a moment is interpolated by capture time between the two kept frames around it (a real frame's moment is its capture
// time), so the snap to a real frame, D's change and the jitter of the capture times are in the expected step and only the
// pictures' own error is left; a t that does not follow the capture times is not. Pairs across the bar's wrap at the right
// edge (a jump of more than two steps) are left out. The timing: consecutive presents' frame times lie whole refreshes apart
// (a moment taken late does not), and their screen times one refresh apart (a missed refresh; printed only).
AdaptiveFigures Analyse(const OutputStage::AdaptiveRecords &records, double refresh_ms)
{
	std::map<uint64_t, double> bar_at; // every kept frame by capture time; -1 where its row was not read
	AdaptiveFigures a;
	a.screen_counted = records.screen_interval_ms.size();
	std::vector<double> waits;
	for (const OutputStage::AdaptiveFrameRecord &f : records.frames) {
		bar_at[f.capture_ns] = f.probe_x;
		a.longest_wait_ms = std::max(a.longest_wait_ms, f.wait_ms);
		if (f.wait_ms >= 0.0)
			waits.push_back(f.wait_ms);
	}
	if (!waits.empty()) {
		std::sort(waits.begin(), waits.end());
		a.median_wait_ms = waits[waits.size() / 2];
	}
	auto bar_of_pair = [&](uint64_t capture_ns, double *x) {
		const auto it = bar_at.find(capture_ns);
		if (it == bar_at.end() || it->second < 0.0)
			return false;
		*x = it->second;
		return true;
	};
	// The bar at moment s, from the two kept frames around it (both read, no wrap between them).
	auto bar_at_moment = [&](uint64_t s, double *x) {
		const auto next = bar_at.lower_bound(s);
		if (next != bar_at.end() && next->first == s) {
			*x = next->second;
			return next->second >= 0.0;
		}
		if (next == bar_at.end() || next == bar_at.begin())
			return false;
		const auto previous = std::prev(next);
		if (previous->second < 0.0 || next->second < 0.0 || std::fabs(next->second - previous->second) > 2.0 * kGameStep)
			return false;
		*x = previous->second + (next->second - previous->second) * (double)(s - previous->first) /
						 (double)(next->first - previous->first);
		return true;
	};
	bool have_previous = false;
	double previous_x = 0.0;
	double previous_expected = 0.0;
	bool hitch_seen = false;
	bool have_moment = false;
	uint64_t last_moment_ns = 0;
	const OutputStage::AdaptivePresentRecord *last = nullptr;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		++a.presents;
		if (p.kind == AdaptiveKind::Between)
			++a.made;
		else if (p.kind == AdaptiveKind::Real)
			++a.real;
		if (!p.new_picture)
			++a.held;
		if (p.kind != AdaptiveKind::Nothing) {
			if (have_moment && p.moment_ns < last_moment_ns)
				++a.moment_back;
			have_moment = true;
			last_moment_ns = p.moment_ns;
		}
		if (p.hitch) {
			++a.hitches;
			if (p.kind == AdaptiveKind::Real)
				++a.hitches_real;
			hitch_seen = true;
		}
		if (hitch_seen)
			a.delay_after_hitch_ms = std::max(a.delay_after_hitch_ms, p.delay_ms);
		else
			a.delay_before_hitch_ms = p.delay_ms;
		a.pending_max = std::max(a.pending_max, p.pending);
		a.late_max_ms = std::max(a.late_max_ms, p.late_ms);
		if (p.pending)
			++a.pending_presents;
		if (last) {
			++a.frame_pairs;
			// A frame time is the time of the refresh its present is for: the intervals are whole refreshes, more than one when the
			// swap chain signalled a refresh late (after a present the compositor held).
			const double interval = (double)(p.frame_ns - last->frame_ns) / 1e6;
			const double refreshes = refresh_ms > 0.0 ? std::max(1.0, std::round(interval / refresh_ms)) : 1.0;
			const double frame_off = std::fabs(interval - refreshes * refresh_ms);
			a.worst_frame_ms = std::max(a.worst_frame_ms, frame_off);
			if (frame_off > 0.5)
				++a.frame_off;
			if (refreshes >= 2.0)
				++a.frame_multi;
			if (p.display_ns && last->display_ns) {
				++a.screen_pairs;
				const double screen_off = std::fabs((double)(p.display_ns - last->display_ns) / 1e6 - refresh_ms);
				a.worst_screen_ms = std::max(a.worst_screen_ms, screen_off);
				if (screen_off > 0.5)
					++a.screen_off;
			}
		}
		last = &p;
		double xa = 0.0, xb = 0.0;
		const bool shown = p.kind != AdaptiveKind::Nothing && p.new_picture && p.probe_x >= 0.0;
		if (shown && bar_of_pair(p.a_capture_ns, &xa) && bar_of_pair(p.b_capture_ns, &xb) && std::fabs(xb - xa) <= 2.0 * kGameStep) {
			a.worst = std::max(a.worst, std::fabs(p.probe_x - (xa + (xb - xa) * p.t)));
			++a.checked;
		}
		double expected = 0.0;
		const bool known = shown && bar_at_moment(p.moment_ns, &expected);
		if (known && have_previous) {
			const double moved = p.probe_x - previous_x;
			const double called_for = expected - previous_expected;
			if (std::fabs(moved) <= 2.0 * kGameStep && std::fabs(called_for) <= 2.0 * kGameStep) {
				a.worst_step = std::max(a.worst_step, std::fabs(moved - called_for));
				++a.steps;
			}
		}
		have_previous = known;
		previous_x = p.probe_x;
		previous_expected = expected;
	}
	std::vector<double> acquire = records.acquire_ms;
	std::sort(acquire.begin(), acquire.end());
	a.acquires = acquire.size();
	if (!acquire.empty()) {
		a.acquire_median_ms = acquire[acquire.size() / 2];
		a.acquire_max_ms = acquire.back();
	}
	return a;
}

// The test pattern at 1280x720 and 60 fps with `motion`, the canvas at that size, 2.5 seconds to settle (the timeline needs
// about half a second for the game's rate, D its first window of 2 seconds), then measure_ms with display timing and
// Adaptive's records. False when the pattern did not report its size.
bool RunScenario(OutputStage &stage, Engine &engine, const TestPatternMotion &motion, uint32_t measure_ms, StatsSnapshot *after,
		 OutputStage::AdaptiveRecords *records)
{
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, motion);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	PumpFor(2500);
	stage.setDisplayTiming(true);
	stage.setAdaptiveRecording(true, kProbeRow);
	PumpFor(measure_ms);
	*after = stage.stats();
	*records = stage.adaptiveRecords();
	stage.setAdaptiveRecording(false, -1);
	stage.setDisplayTiming(false);
	return w == kAdaptiveW && h == kAdaptiveH;
}

// The judged lines of one scenario: game_fps the game's rate; `sized` whether the pattern reported its size.
void JudgeScenario(const char *name, const StatsSnapshot &s, const AdaptiveFigures &a, double monitor_hz, double game_fps, bool sized)
{
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	char line[1200];
	std::snprintf(line, sizeof(line),
		      "Adaptive, %s: real %.1f fps, shown %.1f fps, D %.1f ms (mean %.1f), generator %.3f ms (%llu timed; the frames "
		      "that computed their pair's fields: median %.3f ms, largest %.3f ms, %llu timed); %llu "
		      "presents: %llu made, %llu real, %llu held, %llu hitches; display: interval %.2f ms (one refresh %.2f ms), %llu "
		      "missed of %llu; timing: %llu frame intervals (%llu of two refreshes or more, %llu off the refreshes by more than "
		      "0.5 ms), the largest difference from whole refreshes %.2f ms, woken at most %.2f ms late, %llu screen "
		      "intervals (%llu off), %.2f ms; bar positions: %llu checked, the largest distance from its place %.2f pixel; "
		      "steps: %llu compared with the steps the moments call for, the largest difference %.2f pixel",
		      name, s.adaptive_real_fps, s.adaptive_shown_fps, s.adaptive_delay_ms, s.adaptive_delay_mean_ms, s.generator_ms,
		      (unsigned long long)s.generator_timed, s.generator_new_pair_median_ms, s.generator_new_pair_max_ms,
		      (unsigned long long)s.generator_new_pair_timed, (unsigned long long)a.presents, (unsigned long long)a.made,
		      (unsigned long long)a.real, (unsigned long long)a.held, (unsigned long long)a.hitches, s.display_interval_ms,
		      refresh_ms, (unsigned long long)s.display_missed, (unsigned long long)s.displayed,
		      (unsigned long long)a.frame_pairs, (unsigned long long)a.frame_multi, (unsigned long long)a.frame_off,
		      a.worst_frame_ms, a.late_max_ms, (unsigned long long)a.screen_pairs, (unsigned long long)a.screen_off,
		      a.worst_screen_ms,
		      (unsigned long long)a.checked, a.worst, (unsigned long long)a.steps, a.worst_step);
	Line(line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: acquire() (printed, not judged): %zu pictures, median %.3f ms, max %.3f ms; "
		      "repeat results not back yet at a present: at most %u, at %llu of %llu presents", name, a.acquires,
		      a.acquire_median_ms, a.acquire_max_ms, a.pending_max, (unsigned long long)a.pending_presents,
		      (unsigned long long)a.presents);
	Line(line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the game's real rate reads %.0f fps (within 1)", name, game_fps);
	Check(sized && std::fabs(s.adaptive_real_fps - game_fps) <= 1.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: one frame is shown per monitor refresh (the mean interval on the screen "
		      "within 0.5 ms of one refresh, at least 99 %% of the presents seen)", name);
	Check(sized && refresh_ms > 0.0 && s.displayed >= 30 && std::fabs(s.display_interval_ms - refresh_ms) <= 0.5 &&
		      s.display_missed * 100 <= s.displayed,
	      line);
	// The program's own part is judged: each frame time is the time of the refresh its present is for, so the intervals are
	// whole refreshes (a thread that took its refresh late, the bug this line found, gave 22.6, 15.7 and 11.7 ms). Whether
	// each present reached the screen at the next refresh also depends on the graphics card and the compositor (a missed
	// refresh with the output thread on time was measured on 2026-11-16; after one the swap chain may signal the next refresh
	// a refresh late, which makes a frame interval of two refreshes), so the screen intervals are printed here and judged by
	// the live check (the owner's decision of plan 7 for lines that depend on the compositor).
	std::snprintf(line, sizeof(line), "Adaptive, %s: on the screen %llu intervals between presents, %llu missed refreshes (an "
		      "interval more than 0.5 ms from one refresh), the largest difference %.2f ms (printed, not judged: a missed refresh "
		      "by the graphics card or the compositor; the live check judges the screen)", name,
		      (unsigned long long)a.screen_pairs, (unsigned long long)a.screen_off, a.worst_screen_ms);
	Line(line);
	// The live check counts the screen intervals as the screen times arrive (OutputStage::AdaptiveRecords::screen_interval_ms),
	// over the whole period; here the records' own pairs are counted too. The stage counts the screen times of the presents
	// that were in flight when the recording started as well (about 3 refreshes of them: it was 3 more in each scenario of the
	// first run), and the records' pairs miss the screen times that had not arrived when they were read, so the two agree
	// within a few.
	std::snprintf(line, sizeof(line), "Adaptive, %s: the stage counted %llu screen intervals as the screen times arrived, the "
		      "records' presents give %llu (within 5 of each other)", name, (unsigned long long)a.screen_counted,
		      (unsigned long long)a.screen_pairs);
	Check(sized && a.screen_pairs >= 30 && a.screen_counted + 5 >= a.screen_pairs && a.screen_counted <= a.screen_pairs + 5, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the presents' frame times are the refreshes' own (each interval within 0.5 "
		      "ms of a whole number of refreshes, one unless the swap chain signalled a refresh late)", name);
	Check(sized && refresh_ms > 0.0 && a.frame_pairs >= 30 && a.worst_frame_ms <= 0.5, line);
	// The refresh times do not show how late the thread took its refreshes (RefreshTime keeps them on the grid): that is
	// judged here, so that a stall of the output thread stays visible.
	std::snprintf(line, sizeof(line), "Adaptive, %s: the output thread woke for each refresh at most 4 ms late (the wake minus the "
		      "refresh time)", name);
	Check(sized && a.presents >= 30 && a.late_max_ms <= 4.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: frames are made between the game's frames", name);
	Check(sized && a.made > 0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the bar is where its real frames and the moment shown put it, within 1 "
		      "pixel", name);
	Check(sized && a.checked >= 30 && a.worst <= 1.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: each step of the bar is the step its two moments call for (the real "
		      "frames' bar by capture time), within 1 pixel", name);
	Check(sized && a.steps >= 30 && a.worst_step <= 1.0, line);
}

// The scaling chain under Adaptive: FSR 1 copies its source first, and Adaptive's source alternates between the real frames
// (BGRA) and the made ones (RGBA); the chain must make no texture per present for that. The picture is drawn larger (a back
// buffer of 1920x1080 for the 1280x720 pattern) so that FSR 1 is used, and screenshots asked for meanwhile put real frames
// between the made ones. Leaves Bilinear and the 640x360 back buffer.
void CheckAdaptiveScalingTextures(OutputStage &stage)
{
	ScalingChoice fsr;
	fsr.filter = ScalingFilter::Fsr1;
	stage.resize(1920, 1080);
	stage.setScaling(fsr);
	bool used = false;
	for (int waited = 0; waited < 5000 && !used; waited += 50) {
		PumpFor(50);
		used = stage.stats().scaling_filter == ScalingFilter::Fsr1;
	}
	// The first presents with the filter are past, a real frame among them (a screenshot asks for one), so that the chain has
	// drawn both formats before the textures are counted.
	PumpFor(200);
	{
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		stage.captureFrame(&pixels, &width, &height, 1000);
	}
	PumpFor(200);
	stage.setAdaptiveRecording(true, -1);
	const uint64_t made_before = stage.scalingTexturesMade();
	int captures = 0;
	for (int i = 0; i < 4; ++i) {
		PumpFor(350);
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		if (stage.captureFrame(&pixels, &width, &height, 1000))
			++captures;
	}
	PumpFor(300);
	const uint64_t made_after = stage.scalingTexturesMade();
	const StatsSnapshot s = stage.stats();
	const OutputStage::AdaptiveRecords records = stage.adaptiveRecords();
	stage.setAdaptiveRecording(false, -1);
	uint64_t made = 0, real = 0;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		if (p.kind == AdaptiveKind::Between)
			++made;
		else
			++real;
	}
	char line[400];
	std::snprintf(line, sizeof(line), "Adaptive with FSR 1 drawing larger: the filter %s, %llu presents (%llu made, %llu real or "
		      "the newest picture), %d screenshots taken, %llu textures made by the scaling chain in those 2 seconds",
		      used ? "in use" : "not in use", (unsigned long long)records.presents.size(), (unsigned long long)made,
		      (unsigned long long)real, captures, (unsigned long long)(made_after - made_before));
	Line(line);
	Check(used && s.scaling_filter == ScalingFilter::Fsr1 && made > 0 && real > 0 && made_after == made_before,
	      "with Adaptive and FSR 1 the scaling chain makes no texture in 2 seconds of steady presents of made and real frames");
	stage.setScaling(ScalingChoice{});
	stage.resize(640, 360);
	PumpFor(300);
}

} // namespace

void CheckGeneratorBench()
{
	Line("frame generator: still test frames at 1920x1080 on a device of its own");
	GenBench bench;
	std::string error;
	const bool ready = bench.init(&error);
	if (!ready)
		Line("frame generator bench: " + error);
	Check(ready, "the frame generator's shaders are compiled ahead and its textures made for 1920x1080");
	if (!ready)
		return;
	char line[160];
	std::snprintf(line, sizeof(line), "frame generator bench: the shaders were compiled ahead in %llu ms",
		      (unsigned long long)bench.compileMs());
	Line(line);
	Scenes scenes;
	const bool made = MakeScenes(bench, &scenes);
	Check(made, "the generator bench's pictures are made");
	if (!made)
		return;
	CheckMotionField(bench, scenes);
	CheckSmallObjects(bench, scenes);
	CheckFramesAtT(bench, scenes);
	CheckOcclusion(bench, scenes);
	CheckMovingBackground(bench, scenes);
	CheckParallax(bench);
	CheckFade(bench, scenes);
	CheckCuts(bench, scenes);
	CheckSubPixel(bench, scenes);
	CheckNoisyPatch(bench, scenes);
	CheckPeriodicScrolls(bench);
	CheckTemporalFollows(bench);
	PrintPixelArt(bench);
	MeasurePanMargins(bench, scenes);
	CheckFrameTiming(bench, scenes);
	CheckEdgeDenseTiming(bench, scenes);
	CompareWithAmd(bench, scenes);
	CheckOddHeight(bench, scenes);
	char setting[4096];
	std::snprintf(setting, sizeof(setting),
		      "generator bench, the fixed setting (printed): blocks of 8 by 8 pixels, %d levels, a full search of %d pixels each way "
		      "at the smallest level (motion up to %d pixels per pair at the frame's size); two fields per pair, A to B and B to "
		      "A, from the same kernels; a match's cost its mean-removed sum (each block's own mean taken off) plus %.0f per pixel "
		      "away from the predicted vector (the parent's doubled vector; at the smallest level the block's vector in the "
		      "previous pair, a candidate too, when the pair starts at the frame the previous pair ended at and that pair was no "
		      "scene cut, else zero); a block matching badly when that sum is above %u, or above %u and above %.2f of the "
		      "block's own variation (at the frame's size %.2f times the pair's noise cost in place of %u when that is more: the "
		      "median, over the flattest of the forward blocks the backward field answers that vary at all (an own variation of "
		      "at least %u: black bars left out; by bins of half an octave, up to the bin that brings them to %.2f of those blocks "
		      "or more), of their sums against A moved by the best of nine half-pixel offsets); a scene cut when more than %u "
		      "tenths of the smallest level's blocks match badly in the forward field and in the backward field; every level "
		      "smoothed before "
		      "the next refines it (the smaller levels %d times), a block keeping its own vector unless the 3 by 3 median's "
		      "mean-removed sum is within %u of its own; two vectors the same motion within %d pixels (across plus down); a block "
		      "whose vector the other field does not move back first takes the best of its neighbours' vectors, zero and the other "
		      "field's vectors there reversed that the other field does move back and that it matches well or (outside an "
		      "occluded area) within %u of its own, a block "
		      "the other field moves back with a sum above the bad floor one that matches well and is at least that much better, "
		      "and either one that matches at least two of its 4 by 4 quarters exactly (within %.2f of the quarter's variation) "
		      "and more of them than its own vector; a block left with no true match (it matches "
		      "badly, or at least %d of its 8 neighbours are not answered either, or it is answered but matches badly, borders an "
		      "unanswered block and matches in none of its 4 by 4 quarters within %.2f of the quarter's variation) takes the "
		      "consistent vector the most positions of a square of %d by %d positions %d blocks apart around it lie near (within "
		      "the same motion; else of one twice as wide); a block that straddles two motions giving each pixel the vector among "
		      "its own and its neighbours' under which the pixel's 3 by 3 window matches within %.0f times its share of the bad "
		      "floor (a half pixel allowed for) and that the other frame's pixels move back, else its fill vector; two samples "
		      "agreeing within %.0f levels once the block's brightness "
		      "change is taken off, and agreeing well within %.0f (or within %.0f times the pair's noise cost per pixel when that "
		      "is more, at most %.0f)",
		      GeneratorSetting::kLevels, GeneratorSetting::kSearch,
		      GeneratorSetting::Reach(), (double)GeneratorSetting::kLambda, GeneratorSetting::kCutBlockSad,
		      GeneratorSetting::kPoorFloor, (double)GeneratorSetting::kPoorFraction, (double)GeneratorSetting::kNoiseFactor,
		      GeneratorSetting::kPoorFloor, GeneratorSetting::kNoiseLeastVariation, (double)GeneratorSetting::kFlatShare,
		      GeneratorSetting::kCutTenths, GeneratorSetting::kSmallLevelPasses,
		      GeneratorSetting::kMedianKeepMargin, GeneratorSetting::kSameMotion, GeneratorSetting::kMedianKeepMargin,
		      (double)GeneratorSetting::kExactFraction, GeneratorSetting::kOccludedNeighbours,
		      (double)GeneratorSetting::kPartFraction, GeneratorSetting::kFillWindow,
		      GeneratorSetting::kFillWindow, GeneratorSetting::kFillStride, (double)GeneratorSetting::kWindowFactor,
		      (double)GeneratorSetting::kAgreeLevels,
		      (double)GeneratorSetting::kAgreeWellLevels, (double)GeneratorSetting::kAgreeNoise,
		      (double)GeneratorSetting::kAgreeLevels);
	Line(setting);
}

void CheckRepeatBench(OutputStage &stage)
{
	Line("repeat detection: still pictures at 1920x1080 on a device of its own");
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	bool ready = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
						 2, D3D11_SDK_VERSION, &device, nullptr, &context));
	RepeatDetector detector;
	if (ready) {
		detector.start(device.Get(), context.Get());
		const ULONGLONG start = GetTickCount64();
		while (!detector.ready() && detector.error().empty() && GetTickCount64() - start < 10000)
			Sleep(5);
		ready = detector.ready();
	}
	if (!ready)
		Line("repeat detection bench: " + (detector.error().empty() ? std::string("no device, or not built within 10 s") : detector.error()));
	Check(ready, "the repeat detection's shader is compiled ahead");
	if (ready) {
		auto upload = [&](const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height, BenchFrame *frame) {
			D3D11_TEXTURE2D_DESC td = {};
			td.Width = width;
			td.Height = height;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			const D3D11_SUBRESOURCE_DATA data = {bgra.data(), width * 4, 0};
			return SUCCEEDED(device->CreateTexture2D(&td, &data, &frame->texture)) &&
			       SUCCEEDED(device->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
		};
		const std::vector<uint8_t> base = CropCanvas(PatternCanvas(kCanvasW, kCanvasH, 5, 40.0, 175.0), 32, 16);
		BenchFrame a, same, patch, cursor, noise;
		const bool made = upload(base, kW, kH, &a) && upload(base, kW, kH, &same) &&
				  upload(Brightened(base, 1000, 496, 4, 4, 100), kW, kH, &patch) &&
				  upload(Brightened(base, 300, 200, 2, 2, 40), kW, kH, &cursor) && upload(Noisy(base), kW, kH, &noise);
		Check(made, "the repeat detection bench's pictures are made");
		if (made) {
			struct Case {
				const char *name;
				BenchFrame *picture;
			};
			const Case cases[] = {{"the same picture", &same}, {"one 4 by 4 patch brighter by 100", &patch},
					      {"a cursor of 2 by 2 pixels brighter by 40", &cursor}, {"one level of noise on every pixel", &noise}};
			BlockDiffFigures figures[4];
			bool compared[4] = {};
			char line[480];
			for (int i = 0; i < 4; ++i) {
				compared[i] = detector.compare(cases[i].picture->srv.Get(), a.srv.Get(), kW, kH, &figures[i]);
				std::snprintf(line, sizeof(line), "repeat detection, %s: %u blocks, the largest block figure %u (a mean of %.2f "
					      "levels), %u changed blocks: %s", cases[i].name, figures[i].blocks, figures[i].largest,
					      figures[i].largest / 64.0, figures[i].changed, IsRepeat(figures[i]) ? "a repeat" : "a new frame");
				Line(line);
			}
			Check(compared[0] && figures[0].blocks == 240u * 135u && figures[0].largest == 0 && IsRepeat(figures[0]),
			      "identical pictures read as a repeat (no block differs)");
			Check(compared[1] && !IsRepeat(figures[1]) && figures[1].changed == 1,
			      "a picture with one changed 4 by 4 patch reads as a new frame, with one changed block");
			Check(compared[2] && !IsRepeat(figures[2]), "a change of 2 by 2 pixels by 40 levels (a cursor) reads as a new frame");
			Check(compared[3] && IsRepeat(figures[3]), "one level of noise on every pixel reads as a repeat");

			// The cost of one comparison with its read-back wait on the output thread (one untimed run first).
			BlockDiffFigures ignored;
			detector.compare(patch.srv.Get(), a.srv.Get(), kW, kH, &ignored);
			std::vector<double> ms;
			for (int i = 0; i < 7; ++i) {
				const uint64_t before = NowNs();
				const bool ok = detector.compare(patch.srv.Get(), a.srv.Get(), kW, kH, &ignored);
				ms.push_back(ok ? (double)(NowNs() - before) / 1e6 : -1.0);
			}
			std::sort(ms.begin(), ms.end());
			std::snprintf(line, sizeof(line), "repeat detection, the cost of one comparison of 1920x1080 pictures with its read-back "
				      "(printed, not judged): min %.3f ms, median %.3f ms, max %.3f ms of 7", ms.front(), ms[ms.size() / 2],
				      ms.back());
			Line(line);

			// A size that is not a multiple of 8: 1366 by 768 has a last, partial column of blocks (x 1360 to 1365).
			constexpr uint32_t kEdgeW = 1366;
			constexpr uint32_t kEdgeH = 768;
			std::vector<uint8_t> odd((size_t)kEdgeW * kEdgeH * 4);
			for (uint32_t y = 0; y < kEdgeH; ++y)
				std::memcpy(&odd[(size_t)y * kEdgeW * 4], &base[(size_t)y * kW * 4], (size_t)kEdgeW * 4);
			std::vector<uint8_t> odd_patch = odd;
			for (uint32_t y = 300; y < 302; ++y)
				for (uint32_t x = 1362; x < 1364; ++x)
					for (uint32_t ch = 0; ch < 3; ++ch) {
						uint8_t &v = odd_patch[((size_t)y * kEdgeW + x) * 4 + ch];
						v = (uint8_t)std::min(255, v + 40);
					}
			BenchFrame odd_a, odd_same, odd_changed;
			const bool odd_made = upload(odd, kEdgeW, kEdgeH, &odd_a) && upload(odd, kEdgeW, kEdgeH, &odd_same) &&
					      upload(odd_patch, kEdgeW, kEdgeH, &odd_changed);
			Check(odd_made, "the repeat detection bench's pictures of 1366x768 are made");
			if (odd_made) {
				BlockDiffFigures same_figures, changed_figures;
				const bool same_ok = detector.compare(odd_same.srv.Get(), odd_a.srv.Get(), kEdgeW, kEdgeH, &same_figures);
				const bool changed_ok = detector.compare(odd_changed.srv.Get(), odd_a.srv.Get(), kEdgeW, kEdgeH, &changed_figures);
				std::snprintf(line, sizeof(line), "repeat detection at 1366x768 (171 by 96 blocks, the last column 6 pixels wide): "
					      "identical pictures: %u blocks, largest figure %u, %s; a 2 by 2 patch brighter by 40 at x 1362: %u blocks, "
					      "largest figure %u, %u changed blocks, %s", same_figures.blocks, same_figures.largest,
					      IsRepeat(same_figures) ? "a repeat" : "a new frame", changed_figures.blocks, changed_figures.largest,
					      changed_figures.changed, IsRepeat(changed_figures) ? "a repeat" : "a new frame");
				Line(line);
				Check(same_ok && same_figures.blocks == 171u * 96u && same_figures.largest == 0 && IsRepeat(same_figures),
				      "at 1366x768 identical pictures read as a repeat with a largest figure of 0");
				Check(changed_ok && changed_figures.blocks == 171u * 96u && changed_figures.changed == 1 && !IsRepeat(changed_figures),
				      "at 1366x768 a changed 2 by 2 patch in the last, partial column of blocks is found as one changed block");
			}
		}
	}
	detector.release();

	// On the output stage: the 30 fps pattern moves its bar in every picture, so every picture compared is a new frame.
	stage.setRepeatFigures(true);
	PumpFor(1500);
	const StatsSnapshot s = stage.stats();
	stage.setRepeatFigures(false);
	uint64_t repeats = 0, news = 0;
	for (int i = 0; i < kRepeatBins; ++i) {
		repeats += s.repeat_bins[(size_t)i];
		news += s.new_bins[(size_t)i];
	}
	char line[200];
	std::snprintf(line, sizeof(line), "repeat detection on the output stage, 1.5 s of the moving 30 fps pattern: %llu pictures "
		      "compared, %llu repeats, %llu new frames", (unsigned long long)s.repeat_compared, (unsigned long long)repeats,
		      (unsigned long long)news);
	Line(line);
	Check(s.repeat_compared >= 30 && repeats == 0 && news == s.repeat_compared,
	      "on the output stage every picture of the moving test pattern reads as a new frame");

	// What Task 6 pays on the output thread: the time acquire() takes (the pacing trace's popped to acquired) with the
	// comparison off and on, over at least 60 pictures each.
	for (int pass = 0; pass < 2; ++pass) {
		const bool on = pass == 1;
		stage.setRepeatFigures(on);
		PumpFor(1500); // the detector is built and the first pictures are past
		stage.setDisplayTiming(true); // clears the pacing trace
		std::vector<double> times;
		for (int step = 0; step < 16 && times.size() < 60; ++step) {
			PumpFor(500);
			times.clear();
			for (const PaceRecord &r : stage.paceTrace())
				if (r.popped_ns && r.acquired_ns >= r.popped_ns)
					times.push_back((double)(r.acquired_ns - r.popped_ns) / 1e6);
		}
		const StatsSnapshot cost = stage.stats();
		stage.setDisplayTiming(false);
		stage.setRepeatFigures(false);
		std::sort(times.begin(), times.end());
		const std::string compared = on ? ", " + std::to_string(cost.repeat_compared) + " pictures compared" : std::string();
		char cost_line[300];
		std::snprintf(cost_line, sizeof(cost_line), "repeat detection on the output stage, acquire() with the comparison %s "
			      "(printed, not judged): %zu pictures, median %.3f ms, max %.3f ms%s", on ? "on" : "off", times.size(),
			      times.empty() ? 0.0 : times[times.size() / 2], times.empty() ? 0.0 : times.back(), compared.c_str());
		Line(cost_line);
		Check(times.size() >= 60, on ? "the cost of acquire() with the comparison on is measured over at least 60 pictures"
					     : "the cost of acquire() with the comparison off is measured over at least 60 pictures");
	}
}

void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz)
{
	Line("Adaptive frame generation on the output stage: the test pattern at 60 fps and 1280x720 carrying a slower game");
	TestPatternMotion twenty;
	twenty.step = kGameStep;
	twenty.repeats = {3};
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, twenty);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	stage.setGeneratorTiming(true);
	stage.setGeneration(GenerationKind::Adaptive, 0);
	int ready_ms = -1;
	for (int waited = 0; waited <= 10000; waited += 20) {
		if (stage.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		PumpFor(20);
	}
	const std::string error = stage.frameGenerationError();
	char line[400];
	std::snprintf(line, sizeof(line), "Adaptive was active %d ms after it was asked for (-1: not within 10 s)%s%s", ready_ms,
		      error.empty() ? "" : "; error: ", error.c_str());
	Line(line);
	Check(ready_ms >= 0, "Adaptive frame generation starts (its shaders compiled ahead, its textures made) within 10 seconds");
	if (ready_ms >= 0) {
		const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
		StatsSnapshot s;
		OutputStage::AdaptiveRecords records;
		// A 20 fps game: each picture three times. At 60 Hz the bar moves a third of its 24-pixel step per refresh.
		bool sized = RunScenario(stage, engine, twenty, 3000, &s, &records);
		AdaptiveFigures a = Analyse(records, refresh_ms);
		JudgeScenario("a 20 fps game in the 60 fps pattern", s, a, monitor_hz, 20.0, sized);
		Check(sized && s.generator_timed > 0 && s.generator_ms <= 8.0,
		      "with Adaptive the generator takes at most 8 ms of graphics-card time per made frame at 1280x720");
		// A 30 fps game: each picture twice; half a step per refresh.
		TestPatternMotion thirty = twenty;
		thirty.repeats = {2};
		sized = RunScenario(stage, engine, thirty, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("a 30 fps game in the 60 fps pattern", s, a, monitor_hz, 30.0, sized);
		// Uneven repeats: 2, 3, 2, 3 (24 new frames a second, 33 and 50 ms apart): the positions follow the capture times
		// (the steps against the moments' steps by capture time).
		TestPatternMotion uneven = twenty;
		uneven.repeats = {2, 3};
		sized = RunScenario(stage, engine, uneven, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("uneven repeats (2, 3, 2, 3) in the 60 fps pattern", s, a, monitor_hz, 24.0, sized);
		// A hitch: after 3.5 seconds of the pattern (inside the measured window) nothing comes for 50 ms.
		TestPatternMotion hitch = twenty;
		hitch.hitch_after = 210;
		hitch.hitch_ms = 50;
		sized = RunScenario(stage, engine, hitch, 3000, &s, &records);
		a = Analyse(records, refresh_ms);
		// Judged as the owner's decision of 2026-11-16 states it (D from the wait 9 in 10 new frames arrive within, not the
		// longest wait): during the hitch the last real picture is shown (held) and the moment never goes back, and one hitch
		// does not raise D to cover itself: after it D is still within the regular wait's range (the median wait of the
		// scenario's new frames, plus the generator's allowance and 15 ms for the jitter of the test pattern's frame times).
		// This replaces the rule "D at least the hitch's wait plus the allowance" of Task 6 fix 1b, itself a replacement of
		// decision 39's "D grows by at least 30 ms".
		const double allowance_ms = (double)kGeneratorAllowanceNs / 1e6;
		const double regular_limit_ms = a.median_wait_ms + allowance_ms + 15.0;
		std::snprintf(line, sizeof(line), "Adaptive, a hitch of 50 ms in a 20 fps game: %llu frame times with a hitch (%llu showing "
			      "a real frame as it is), %llu held presents, %llu presents whose moment went back; the hitch's wait %.1f ms, the "
			      "regular wait %.1f ms, D %.1f ms before it and up to %.1f ms after it (within the regular wait plus the %.0f ms "
			      "allowance and 15 ms: %.1f ms)", (unsigned long long)a.hitches, (unsigned long long)a.hitches_real,
			      (unsigned long long)a.held, (unsigned long long)a.moment_back, a.longest_wait_ms, a.median_wait_ms,
			      a.delay_before_hitch_ms, a.delay_after_hitch_ms, allowance_ms, regular_limit_ms);
		Line(line);
		Check(sized && a.hitches >= 1 && a.hitches_real == a.hitches,
		      "a hitch shows the last real picture (every frame time of the hitch shows a real frame as it is)");
		Check(sized && a.moment_back == 0, "the moment shown never goes back across a hitch");
		// The hitch's wait is seen (about 100 ms: the 50 ms gap of the game and the 50 ms hitch, against about 50 ms without it),
		// and D does not cover it.
		Check(sized && a.longest_wait_ms > 80.0 && a.delay_after_hitch_ms <= regular_limit_ms,
		      "after one hitch D stays within the regular wait's range (it does not rise to cover the hitch's wait)");
		// The capture source opened again at the same size (File > Capture Device, 30 to 60 fps at 1080p): the new pattern's
		// capture times start again near 0, as a DirectShow source's stream time does, while the size, and so the history, is
		// kept. The timeline starts again with the new clock and Adaptive goes on making frames.
		TestPatternMotion reopened = twenty;
		reopened.clock_from_start = true;
		sized = RunScenario(stage, engine, reopened, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("a 20 fps game after the source was opened again at the same size (its clock starting again near 0)", s, a,
			      monitor_hz, 20.0, sized);
		CheckAdaptiveScalingTextures(stage);
	}
	stage.setGeneration(GenerationKind::Off, 0);
	stage.setGeneratorTiming(false);
	engine.setTestPattern(640, 360, 30);
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
	engine.setCanvasSize(640, 360);
	PumpFor(700);
}

} // namespace yavcu
