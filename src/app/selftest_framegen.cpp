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

	// A still frame as a texture the generator (and AMD's generator) can read.
	bool upload(const std::vector<uint8_t> &bgra, BenchFrame *frame)
	{
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kW;
		td.Height = kH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the presenter's frame generation inputs
		const D3D11_SUBRESOURCE_DATA data = {bgra.data(), kW * 4, 0};
		return SUCCEEDED(device_->CreateTexture2D(&td, &data, &frame->texture)) &&
		       SUCCEEDED(device_->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
	}

	// The graphics card's time of `work` in ms (timestamp queries around it, waited for); -1 when it could not be measured.
	double timed(const std::function<void()> &work)
	{
		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		ComPtr<ID3D11Query> disjoint, begin, end;
		device_->CreateQuery(&qd, &disjoint);
		qd.Query = D3D11_QUERY_TIMESTAMP;
		device_->CreateQuery(&qd, &begin);
		device_->CreateQuery(&qd, &end);
		if (!disjoint || !begin || !end)
			return -1.0;
		context_->Begin(disjoint.Get());
		context_->End(begin.Get());
		work();
		context_->End(end.Get());
		context_->End(disjoint.Get());
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
		UINT64 t0 = 0, t1 = 0;
		for (int i = 0; i < 2000 && context_->GetData(disjoint.Get(), &dj, sizeof(dj), 0) == S_FALSE; ++i)
			Sleep(1);
		for (int i = 0; i < 2000 && context_->GetData(begin.Get(), &t0, sizeof(t0), 0) == S_FALSE; ++i)
			Sleep(1);
		for (int i = 0; i < 2000 && context_->GetData(end.Get(), &t1, sizeof(t1), 0) == S_FALSE; ++i)
			Sleep(1);
		if (dj.Disjoint || dj.Frequency == 0 || t1 < t0)
			return -1.0;
		return (double)(t1 - t0) * 1000.0 / (double)dj.Frequency;
	}

	// The time of `work` run `runs` times back to back (an odd number), in ms: the least, the median and the most. All -1 when
	// one run could not be measured. The lines judge the least: the generator's work per frame is fixed, so its least time is
	// its own cost, and only other work on the card (other programs, the self-test's own output stage) makes a run slower. The
	// live check judges the real time under real load.
	struct Timing {
		double min = -1.0;
		double median = -1.0;
		double max = -1.0;
	};
	Timing timedRuns(const std::function<void()> &work, int runs)
	{
		std::vector<double> ms;
		for (int i = 0; i < runs; ++i) {
			const double t = timed(work);
			if (t < 0.0)
				return Timing{};
			ms.push_back(t);
		}
		std::sort(ms.begin(), ms.end());
		return Timing{ms.front(), ms[ms.size() / 2], ms.back()};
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

// The bench's pictures: the bar, the pan, the still box on the pan, and the B of a scene cut (a different, dark pattern).
struct Scenes {
	std::vector<uint8_t> pan_canvas;
	std::vector<uint8_t> box;
	BenchFrame bar_a, bar_b, pan_a, pan_b, box_a, box_b, cut_b;
	BenchFrame small_a[2], small_b[2]; // the small objects (kSmallObjects) on a still textured background
};

bool MakeScenes(GenBench &bench, Scenes *s)
{
	s->pan_canvas = PatternCanvas(kCanvasW, kCanvasH, 1, 40.0, 175.0);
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
	uint32_t poor = 0, blocks = 0;
	const bool cut_read = cut_made && gen.readCutFigures(&poor, &blocks);
	const std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	size_t differing = 0;
	if (cut_made)
		for (size_t i = 0; i < a.size(); i += 4)
			differing += (out[i] != a[i] || out[i + 1] != a[i + 1] || out[i + 2] != a[i + 2]) ? 1 : 0;
	std::snprintf(line, sizeof(line), "generator bench, a scene cut: %u of %u blocks match badly; the frame at t = 0.5 differs "
		      "from A in %zu pixels", poor, blocks, differing);
	Line(line);
	Check(cut_read && poor * 10u > blocks * GeneratorSetting::kCutTenths && differing == 0,
	      "a scene cut gives no blended frame: the frame at t = 0.5 is A as it is");
	// The time of the pair's two motion fields (with their check) and one frame at 1920x1080 (the pan: every block has texture).
	const GenBench::Timing ms = bench.timedRuns([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0, 0.5f); }, 7);
	std::snprintf(line, sizeof(line), "generator bench, both motion fields and one frame of a 1920x1080 pair: min %.3f ms "
		      "(median %.3f, max %.3f of 7) on the graphics card (the limit is 4 ms, judged on the minimum)", ms.min, ms.median,
		      ms.max);
	Line(line);
	Check(ms.min >= 0.0 && ms.min <= 4.0,
	      "both motion fields and one frame of a 1920x1080 pair take at most 4 ms of graphics-card time (the least of 7 runs)");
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
				  : (between ? "its frame could not be read back" : "it gave no frame between the two"));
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

// A sample of a kW x kH B, G, R, A picture at the position (x, y) in pixels (pixel k's centre at k + 0.5), bilinear and clamped
// at the edges, as the generator's sampler reads it; channel c (0 to 2).
double SampleBilinear(const std::vector<uint8_t> &f, double x, double y, int c)
{
	const double u = std::min(std::max(x - 0.5, 0.0), (double)kW - 1.0);
	const double v = std::min(std::max(y - 0.5, 0.0), (double)kH - 1.0);
	const int x0 = (int)std::floor(u);
	const int y0 = (int)std::floor(v);
	const int x1 = std::min(x0 + 1, (int)kW - 1);
	const int y1 = std::min(y0 + 1, (int)kH - 1);
	const double fx = u - x0;
	const double fy = v - y0;
	auto at = [&](int px, int py) { return (double)f[((size_t)py * kW + (size_t)px) * 4 + (size_t)c]; };
	const double top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
	const double bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
	return top + (bottom - top) * fy;
}

// What one region of a frame at t is judged on: the mean and the largest absolute difference over blue, green and red, and
// the pixels counted.
struct RegionFigures {
	double mean = 256.0;
	int largest = 256;
	size_t pixels = 0;
};

// The difference of `out` from `reference(x, y, c)` over the pixels whose centre `in(cx, cy)` accepts.
RegionFigures Region(const std::vector<uint8_t> &out, const std::function<bool(double, double)> &in,
		     const std::function<double(int, int, int)> &reference)
{
	RegionFigures r;
	double sum = 0.0;
	r.largest = 0;
	for (int y = 0; y < (int)kH; ++y)
		for (int x = 0; x < (int)kW; ++x) {
			if (!in((double)x + 0.5, (double)y + 0.5))
				continue;
			++r.pixels;
			for (int c = 0; c < 3; ++c) {
				const double d = std::fabs((double)out[((size_t)y * kW + (size_t)x) * 4 + (size_t)c] - reference(x, y, c));
				sum += d;
				r.largest = std::max(r.largest, (int)std::lround(d));
			}
		}
	r.mean = r.pixels ? sum / (3.0 * (double)r.pixels) : 256.0;
	return r;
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
// background moves (want_x, want_y) from A to B. For each set: how many blocks have a vector other than the background's
// after the smoothing (a vector won by chance), their mean-removed sums and how many of those are at most half of
// kCutBlockSad (the ones a keep-own rule that also needs "own sum low" would still keep), and what the forward-backward
// check finds and gives them. Then the whole frame's check figures.
void PrintNoMatchBlocks(FrameGenerator &gen, const char *scene, const std::function<bool(int, int)> &covered,
			const std::function<bool(int, int)> &uncovered, int want_x, int want_y)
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
		const int wx = d == 0 ? want_x : -want_x;
		const int wy = d == 0 ? want_y : -want_y;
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
				if (v.x != wx || v.y != wy) {
					++stray;
					least = std::min(least, v.sad);
					most = std::max(most, v.sad);
					low += v.sad <= GeneratorSetting::kCutBlockSad / 2 ? 1 : 0;
				}
				inconsistent += f.check != MotionVector::kConsistent ? 1 : 0;
				filled += f.check == MotionVector::kFilled ? 1 : 0;
				if (f.x == wx && f.y == wy) {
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
		std::snprintf(part, sizeof(part), "%sthe %zu blocks of %s: after the smoothing %zu have a vector other than (%d, %d)%s; "
			      "after the check's repair %zu are not answered by the other field, %zu of them take the background's vector; "
			      "finished, %zu have (%d, %d)%s%s", d ? "; of " : "of ", blocks,
			      d == 0 ? "A whose content B covers" : "B whose content A covered", stray, wx, wy, sums, inconsistent, filled,
			      right, wx, wy, others.empty() ? "" : ", the first others: ", others.c_str());
		text += part;
	}
	char whole[400];
	std::snprintf(whole, sizeof(whole), "; the background's vector (%d, %d), %u blocks; in the whole frame the other field does "
		      "not answer %u forward and %u backward blocks, of which %u and %u are repaired and %u and %u take the "
		      "background's vector", figures.background_x, figures.background_y, figures.background_blocks,
		      figures.unanswered[0], figures.unanswered[1], figures.repaired[0], figures.repaired[1], figures.filled[0],
		      figures.filled[1]);
	Line(text + whole);
}

// A box moving over a still patterned background, at t = 1/3, 1/2 and 3/4 (the box 8.33, 12.5 and 18.75 pixels on across, not
// whole pixels). Three regions, each shrunk by 2 pixels at its borders (a sub-pixel edge is blended): inside the box at t
// against the processor's own bilinear samples of A moved back by t and of B moved forward by 1 - t, mixed by 1 - t and t;
// the strip the box has left (background in A's box, visible at t) and the strip it is moving to cover (background in B's box,
// visible at t), both against the still background. Then the blocks with no true match.
void CheckOcclusion(GenBench &bench)
{
	FrameGenerator &gen = bench.generator();
	const std::vector<uint8_t> background = PanFrame(PatternCanvas(kCanvasW, kCanvasH, 1, 40.0, 175.0), 0, 0);
	const std::vector<uint8_t> box = PatternCanvas((uint32_t)kOccW, (uint32_t)kOccH, 55, 30.0, 200.0);
	std::vector<uint8_t> a = background, b = background;
	for (int y = 0; y < kOccH; ++y)
		for (int x = 0; x < kOccW; ++x)
			for (int c = 0; c < 4; ++c) {
				const uint8_t v = box[((size_t)y * kOccW + (size_t)x) * 4 + (size_t)c];
				a[((size_t)(kOccY + y) * kW + (size_t)(kOccX + x)) * 4 + (size_t)c] = v;
				b[((size_t)(kOccY + kOccVy + y) * kW + (size_t)(kOccX + kOccVx + x)) * 4 + (size_t)c] =
					c < 3 ? (uint8_t)std::min((int)v + kOccBrighter, 255) : v;
			}
	BenchFrame fa, fb;
	const bool uploaded = bench.upload(a, &fa) && bench.upload(b, &fb);
	Check(uploaded, "the occlusion scene's pictures are made");
	if (!uploaded)
		return;
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	std::vector<uint8_t> out;
	char line[480];
	char what[240];
	for (const double t : moments) {
		const bool made = gen.makeFrame(fa.srv.Get(), fb.srv.Get(), 8, (float)t) && ReadOutput(bench, &out);
		// The box at t, and B's box, as real rectangles (left, top, right, bottom).
		const double tx0 = kOccX + kOccVx * t, ty0 = kOccY + kOccVy * t;
		const double tx1 = tx0 + kOccW, ty1 = ty0 + kOccH;
		const double bx0 = kOccX + kOccVx, by0 = kOccY + kOccVy;
		auto inside = [](double cx, double cy, double x0, double y0, double x1, double y1, double margin) {
			return cx >= x0 + margin && cx <= x1 - margin && cy >= y0 + margin && cy <= y1 - margin;
		};
		auto away_from_box = [&](double cx, double cy) { return !inside(cx, cy, tx0, ty0, tx1, ty1, -2.0); };
		RegionFigures box_in, uncovered, covered;
		if (made) {
			box_in = Region(out, [&](double cx, double cy) { return inside(cx, cy, tx0, ty0, tx1, ty1, 2.0); },
					[&](int x, int y, int c) {
						const double ax = (double)x + 0.5 - t * kOccVx, ay = (double)y + 0.5 - t * kOccVy;
						const double sx = (double)x + 0.5 + (1.0 - t) * kOccVx, sy = (double)y + 0.5 + (1.0 - t) * kOccVy;
						return (1.0 - t) * SampleBilinear(a, ax, ay, c) + t * SampleBilinear(b, sx, sy, c);
					});
			const auto still = [&](int x, int y, int c) { return (double)background[((size_t)y * kW + (size_t)x) * 4 + (size_t)c]; };
			uncovered = Region(out, [&](double cx, double cy) {
				return inside(cx, cy, kOccX, kOccY, kOccX + kOccW, kOccY + kOccH, 2.0) && away_from_box(cx, cy);
			}, still);
			covered = Region(out, [&](double cx, double cy) {
				return inside(cx, cy, bx0, by0, bx0 + kOccW, by0 + kOccH, 2.0) && away_from_box(cx, cy);
			}, still);
		}
		std::snprintf(line, sizeof(line), "generator bench, the occlusion scene at t = %.3f (the box %.2f pixels right, %.2f down "
			      "of its place in A): inside the box mean %.3f, largest %d of 255 (%zu pixels); the strip it has left mean "
			      "%.3f, largest %d (%zu pixels); the strip it is covering mean %.3f, largest %d (%zu pixels)", t,
			      kOccVx * t, kOccVy * t, box_in.mean, box_in.largest, box_in.pixels, uncovered.mean, uncovered.largest,
			      uncovered.pixels, covered.mean, covered.largest, covered.pixels);
		Line(line);
		std::snprintf(what, sizeof(what), "inside the moving box at t = %.3f the picture is A's and B's box mixed by t (mean at most 2 "
			      "of 255 from the processor's own mix)", t);
		Check(made && box_in.pixels > 0 && box_in.mean <= 2.0, what);
		std::snprintf(what, sizeof(what), "the strip the moving box has left shows the background in place at t = %.3f (mean at most 2)", t);
		Check(made && uncovered.pixels > 0 && uncovered.mean <= 2.0, what);
		std::snprintf(what, sizeof(what), "the strip the moving box is covering shows the background in place at t = %.3f (mean at most 2)", t);
		Check(made && covered.pixels > 0 && covered.mean <= 2.0, what);
	}
	// A's blocks wholly inside B's box and not touching A's box (B covers them), and B's blocks wholly inside A's box and not
	// touching B's box (A covered them).
	auto inside_rect = [](int bx, int by, int x0, int y0, int w, int h) {
		return bx * 8 >= x0 && bx * 8 + 8 <= x0 + w && by * 8 >= y0 && by * 8 + 8 <= y0 + h;
	};
	auto touches_rect = [](int bx, int by, int x0, int y0, int w, int h) {
		return bx * 8 < x0 + w && bx * 8 + 8 > x0 && by * 8 < y0 + h && by * 8 + 8 > y0;
	};
	const int bx0 = kOccX + kOccVx, by0 = kOccY + kOccVy;
	PrintNoMatchBlocks(gen, "the occlusion scene",
			   [&](int bx, int by) {
				   return inside_rect(bx, by, bx0, by0, kOccW, kOccH) && !touches_rect(bx, by, kOccX, kOccY, kOccW, kOccH);
			   },
			   [&](int bx, int by) {
				   return inside_rect(bx, by, kOccX, kOccY, kOccW, kOccH) && !touches_rect(bx, by, bx0, by0, kOccW, kOccH);
			   },
			   0, 0);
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
	uint32_t bw = 0, bh = 0, poor = 0, blocks = 0;
	const bool read = gen.computeMotion(fa.srv.Get(), fb.srv.Get(), 10) &&
			  gen.readField(FrameGenerator::Field::Forward, &forward, &bw, &bh) &&
			  gen.readField(FrameGenerator::Field::Backward, &backward, &bw, &bh) && gen.readCutFigures(&poor, &blocks);
	size_t still = 0;
	double change = 0.0;
	for (size_t i = 0; read && i < forward.size(); ++i) {
		still += (forward[i].x == 0 && forward[i].y == 0 && backward[i].x == 0 && backward[i].y == 0) ? 1 : 0;
		change += forward[i].change;
	}
	char line[480];
	std::snprintf(line, sizeof(line), "generator bench, the fade (B %d levels brighter in every channel, nothing moving): %zu of "
		      "%zu blocks have (0, 0) in both fields; the forward field's mean brightness change %.3f levels; %u of %u blocks "
		      "match badly", kFadeLevels, still, forward.size(), forward.empty() ? 0.0 : change / (double)forward.size(), poor,
		      blocks);
	Line(line);
	Check(read && forward.size() == (size_t)bw * bh && bw == 240 && bh == 135 && still == forward.size(),
	      "in a fade every block of both motion fields has the vector (0, 0)");
	Check(read && blocks == bw * bh && poor * 10u <= blocks * GeneratorSetting::kCutTenths, "a fade is not a scene cut");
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
			      "largest %d of 255 (%zu pixels)", t, kFadeLevels * t, frame.mean, frame.largest, frame.pixels);
		Line(line);
		std::snprintf(what, sizeof(what), "the frame at t = %.3f of a fade is A plus t times the change (a mean of at most 1 level)", t);
		Check(made && frame.pixels == (size_t)kW * kH && frame.mean <= 1.0, what);
	}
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
	Line(line);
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

// The timing Task 6's figure uses: with setTiming on, a few frames give a graphics-card time above 0 and below 8 ms; off, none.
// Then the cost of one more frame from a field that is already made (what each extra Adaptive frame costs).
void CheckFrameTiming(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	char line[400];
	gen.setTiming(true);
	bool made = true;
	for (int i = 0; i < 6; ++i)
		made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f) && made;
	bench.context()->Flush();
	double ms = -1.0;
	bool taken = false;
	for (int i = 0; i < 2000 && !taken; ++i) {
		taken = gen.takeGpuTime(&ms);
		if (!taken)
			Sleep(1);
	}
	gen.setTiming(false);
	made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f) && made;
	bench.context()->Flush();
	Sleep(20);
	double after = -1.0;
	const bool taken_off = gen.takeGpuTime(&after);
	std::snprintf(line, sizeof(line), "generator bench, the generator's own timing: on, %s %.3f ms after six frames; off, %s",
		      taken ? "a time of" : "no time came back,", ms, taken_off ? "a time was returned" : "no time is returned");
	Line(line);
	Check(made && taken && ms > 0.0 && ms < 8.0, "with its timing on, the generator gives a graphics-card time above 0 and below 8 ms");
	Check(made && !taken_off, "with its timing off, the generator gives no time");
	// One frame from reused fields (key 7 is made): the fields are not computed, so this is the warp and the two splats at t.
	const GenBench::Timing frame = bench.timedRuns([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 7, 0.5f); }, 7);
	std::snprintf(line, sizeof(line), "generator bench, one frame at t from fields already made: min %.3f ms (median %.3f, max "
		      "%.3f of 7) on the graphics card (the limit is 1 ms, judged on the minimum)", frame.min, frame.median, frame.max);
	Line(line);
	Check(frame.min >= 0.0 && frame.min <= 1.0,
	      "one frame at t from fields already made takes at most 1 ms of graphics-card time (the least of 7 runs)");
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
		Line(line);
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
	Line(line);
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
	std::snprintf(line, sizeof(line), "generator bench, the pan's blocks that match badly (a mean-removed sum above %u, or above "
		      "%u and above %.2f of the block's own variation): %u of %u", GeneratorSetting::kCutBlockSad,
		      GeneratorSetting::kPoorFloor, (double)GeneratorSetting::kPoorFraction, poor, blocks);
	Line(line);
	Check(cut_read && blocks == 240u * 135u && poor * 10u < blocks, "fewer than a tenth of the pan's blocks match badly (no scene cut)");

	// The still box on the pan: the blocks inside the box (one block in from its edges, where the 3 by 3 smoothing reaches the
	// pan) stay; every block of the background that has a true match moves (the predicate below leaves out the blocks that
	// have none: those that overlap the box in A, or that the box covers in B).
	const bool box_read = gen.computeMotion(s.box_a.srv.Get(), s.box_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t box_still = box_read ? CountVector(field, bw, 106, 134, 59, 76, 0, 0, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the still box on the pan: %zu of %zu blocks inside the box "
		      "have (0, 0)%s", box_still, total, other.c_str());
	Line(line);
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
	const GenBench::Timing ms = bench.timedRuns([&] { gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0); }, 7);
	std::snprintf(line, sizeof(line), "generator bench, both motion fields of a 1920x1080 pair (A to B and B to A, with their "
		      "check): min %.3f ms (median %.3f, max %.3f of 7) on the graphics card (the limit is 3 ms, judged on the minimum)",
		      ms.min, ms.median, ms.max);
	Line(line);
	Check(ms.min >= 0.0 && ms.min <= 3.0,
	      "both motion fields of a 1920x1080 pair take at most 3 ms of graphics-card time (the least of 7 runs)");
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
	CheckOcclusion(bench);
	CheckFade(bench, scenes);
	CheckNoisyPatch(bench, scenes);
	MeasurePanMargins(bench, scenes);
	CheckFrameTiming(bench, scenes);
	CompareWithAmd(bench, scenes);
	char setting[1800];
	std::snprintf(setting, sizeof(setting),
		      "generator bench, the fixed setting (printed): blocks of %d by %d pixels, %d levels, a full search of %d pixels each way "
		      "at the smallest level (motion up to about 71 pixels per pair at the frame's size); two fields per pair, A to B and "
		      "B to A, from the same kernels; a match's cost its mean-removed sum (each block's own mean taken off) plus %.0f per "
		      "pixel away from the predicted vector; a block matching badly when that sum is above %u, or above %u and above "
		      "%.2f of the block's own variation; a scene cut when more than %u tenths of the forward blocks match badly; every "
		      "level smoothed before the next refines it (the smaller levels %d times), a block keeping its own vector unless "
		      "the 3 by 3 median's mean-removed sum is within %u of its own; two vectors the same motion within %d pixels (across "
		      "plus down); a block whose vector the other field does not move back first takes the best of its neighbours' and "
		      "the background's vectors (the most common consistent one) that the other field does move back and that it "
		      "matches well or within %u of its own, otherwise the background's vector when it has no true match (it matches "
		      "badly, or at least %d of its 8 neighbours are not answered either); two samples agreeing within %.0f levels once "
		      "the block's brightness change is taken off",
		      GeneratorSetting::kBlock, GeneratorSetting::kBlock, GeneratorSetting::kLevels, GeneratorSetting::kSearch,
		      (double)GeneratorSetting::kLambda, GeneratorSetting::kCutBlockSad, GeneratorSetting::kPoorFloor,
		      (double)GeneratorSetting::kPoorFraction, GeneratorSetting::kCutTenths, GeneratorSetting::kSmallLevelPasses,
		      GeneratorSetting::kMedianKeepMargin, GeneratorSetting::kSameMotion, GeneratorSetting::kMedianKeepMargin,
		      GeneratorSetting::kOccludedNeighbours, (double)GeneratorSetting::kAgreeLevels);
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
		auto upload = [&](const std::vector<uint8_t> &bgra, BenchFrame *frame) {
			D3D11_TEXTURE2D_DESC td = {};
			td.Width = kW;
			td.Height = kH;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			const D3D11_SUBRESOURCE_DATA data = {bgra.data(), kW * 4, 0};
			return SUCCEEDED(device->CreateTexture2D(&td, &data, &frame->texture)) &&
			       SUCCEEDED(device->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
		};
		const std::vector<uint8_t> base = CropCanvas(PatternCanvas(kCanvasW, kCanvasH, 5, 40.0, 175.0), 32, 16);
		BenchFrame a, same, patch, cursor, noise;
		const bool made = upload(base, &a) && upload(base, &same) && upload(Brightened(base, 1000, 496, 4, 4, 100), &patch) &&
				  upload(Brightened(base, 300, 200, 2, 2, 40), &cursor) && upload(Noisy(base), &noise);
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
			char line[320];
			for (int i = 0; i < 4; ++i) {
				const ULONGLONG before = GetTickCount64();
				compared[i] = detector.compare(cases[i].picture->srv.Get(), a.srv.Get(), kW, kH, &figures[i]);
				std::snprintf(line, sizeof(line), "repeat detection, %s: %u blocks, the largest block figure %u (a mean of %.2f "
					      "levels), %u changed blocks: %s; %llu ms with the read-back", cases[i].name, figures[i].blocks,
					      figures[i].largest, figures[i].largest / 64.0, figures[i].changed,
					      IsRepeat(figures[i]) ? "a repeat" : "a new frame", (unsigned long long)(GetTickCount64() - before));
				Line(line);
			}
			Check(compared[0] && figures[0].blocks == 240u * 135u && figures[0].largest == 0 && IsRepeat(figures[0]),
			      "identical pictures read as a repeat (no block differs)");
			Check(compared[1] && !IsRepeat(figures[1]) && figures[1].changed == 1,
			      "a picture with one changed 4 by 4 patch reads as a new frame, with one changed block");
			Check(compared[2] && !IsRepeat(figures[2]), "a change of 2 by 2 pixels by 40 levels (a cursor) reads as a new frame");
			Check(compared[3] && IsRepeat(figures[3]), "one level of noise on every pixel reads as a repeat");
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
}

} // namespace yavcu
