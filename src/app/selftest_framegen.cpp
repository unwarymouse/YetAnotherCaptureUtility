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
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/adaptive.h"
#include "output/frame_generator.h"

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
std::vector<uint8_t> Crop(const std::vector<uint8_t> &canvas, uint32_t x0, uint32_t y0)
{
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		std::memcpy(&out[(size_t)y * kW * 4], &canvas[((size_t)(y + y0) * kCanvasW + x0) * 4], (size_t)kW * 4);
	return out;
}

// The pan's frame at the shift (sx, sy) from A.
std::vector<uint8_t> PanFrame(const std::vector<uint8_t> &canvas, int sx, int sy)
{
	return Crop(canvas, (uint32_t)(32 - sx), (uint32_t)(16 - sy));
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
	return bench.upload(BarFrame(kBarX), &s->bar_a) && bench.upload(BarFrame(kBarX + kBarStep), &s->bar_b) &&
	       bench.upload(PanFrame(s->pan_canvas, 0, 0), &s->pan_a) &&
	       bench.upload(PanFrame(s->pan_canvas, kPanX, kPanY), &s->pan_b) && bench.upload(box_a, &s->box_a) &&
	       bench.upload(box_b, &s->box_b) && bench.upload(PanFrame(dark, 0, 0), &s->cut_b);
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
	std::snprintf(line, sizeof(line), "generator bench, the pan's blocks that match badly (a mean above 20 levels): %u of %u", poor, blocks);
	Line(line);
	Check(cut_read && blocks == 240u * 135u && poor * 10u < blocks, "fewer than a tenth of the pan's blocks match badly (no scene cut)");

	// The still box on the pan: the blocks inside the box (one block in from its edges, where the 3 by 3 smoothing reaches the
	// pan) stay; the background two blocks or more away from the box moves.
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

	// The time of one motion field at 1920x1080 (the pan: every block has texture).
	const double ms = bench.timed([&] { gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0); });
	std::snprintf(line, sizeof(line), "generator bench, one motion field of a 1920x1080 pair: %.3f ms on the graphics card "
		      "(the limit is 3 ms)", ms);
	Line(line);
	Check(ms >= 0.0 && ms <= 3.0, "the motion field of a 1920x1080 pair takes at most 3 ms of graphics-card time");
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
}

} // namespace yavcu
