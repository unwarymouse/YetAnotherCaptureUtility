// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d11_presenter.h"
#include "output/d3d10_output_device.h"
#include "output/d3d11_output_device.h"
#include "output/d3d12_output_device.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "core/clock.h"
#include "core/crop.h"
#include "core/geometry.h"
#include "core/scaling.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace

void D3D11Presenter::releaseAll()
{
	stopGeneration(); // fg_wanted_ stays: openRing builds the generator again for the new device
	stopAdaptive();   // adaptive_wanted_ stays: openRing builds it again for the new device
	// Their device goes: both are released now. The detector waits for a running compile; the generator lets go of its
	// build, which finishes on the shared compile worker.
	generator_.release();
	generator_started_ = false;
	detector_.release(); // repeat_wanted_ stays: init starts it again for the new device
	detector_started_ = false;
	detector_release_due_ = false;
	abandonComparisons(); // their results went with the device
	previous_ = OwnTexture{};
	have_previous_ = false;
	previous_error_.clear();
	for (Probe &p : probes_)
		p = Probe{};
	captured_.Reset();
	captured_raw_.Reset();
	frame_view_.Reset();
	frame_.Reset();
	for (auto &t : ring_)
		t.Reset();
	chain_.release();
	last_displayed_count_ = 0;
	last_present_count_ = 0;
	// The presenter's references go first, so that, normally, the device's release destroys the device and the swap chain at once
	// (not while a frame generator build still runs on the shared compile worker: it holds a reference of its own to the device).
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	tearing_allowed_ = false;
	if (out_) {
		out_->release();
		out_.reset();
	}
	frame_w_ = frame_h_ = 0;
	have_frame_ = false;
}

bool D3D11Presenter::init(void *hwnd_ptr, std::string *error)
{
	releaseAll();
	const HWND hwnd = static_cast<HWND>(hwnd_ptr);
	// Plan 16: Direct3D 12 when it is wanted, unless the capture's frames would not open on it; plan 19: Direct3D 10 when it is
	// wanted. Any failure on either, at its device or at what is built on that device (adoptDevice: the scaling chain on its
	// Direct3D 11 device), is a fallback to Direct3D 11.
	bool fell_back = false;
	std::string reason;
	std::unique_ptr<IOutputDevice> other;
	const char *fail_text = nullptr;
	if (wanted_ == Renderer::D3D10) {
		other = std::make_unique<D3D10OutputDevice>(adapter_);
		fail_text = "Direct3D 10 was made to fail by a check";
	} else if (wanted_ == Renderer::D3D12 && !frames_failed_on_d3d12_) {
		other = std::make_unique<D3D12OutputDevice>(adapter_);
		fail_text = "Direct3D 12 was made to fail by a check";
	}
	if (other) {
		const bool made = fail_point_ == RendererFailPoint::Device ? Fail(&reason, fail_text, E_FAIL)
									    : other->create(hwnd, &reason);
		if (made && adoptDevice(std::move(other), &reason))
			return true;
		fell_back = true; // a failed adoptDevice has released everything: Direct3D 11 is built afresh below
	}
	auto d3d11 = std::make_unique<D3D11OutputDevice>(adapter_);
	if (!d3d11->create(hwnd, error)) {
		releaseAll();
		return false;
	}
	if (!adoptDevice(std::move(d3d11), error))
		return false;
	// Noted only now that Direct3D 11 runs: the log line and the box say the output uses Direct3D 11.
	if (fell_back)
		noteRendererFallback(wanted_, reason);
	return true;
}

void D3D11Presenter::noteRendererFallback(Renderer failed, const std::string &reason)
{
	fallback_failed_ = failed;
	fallback_reason_ = reason;
	fallback_pending_ = true;
}

bool D3D11Presenter::takeRendererFallback(std::string *reason, Renderer *failed)
{
	if (!fallback_pending_)
		return false;
	fallback_pending_ = false;
	if (reason)
		*reason = fallback_reason_;
	if (failed)
		*failed = fallback_failed_;
	return true;
}

bool D3D11Presenter::takeRebuildNeeded()
{
	const bool due = rebuild_needed_;
	rebuild_needed_ = false;
	return due;
}

bool D3D11Presenter::adoptDevice(std::unique_ptr<IOutputDevice> device, std::string *error)
{
	out_ = std::move(device);
	tearing_allowed_ = out_->tearing();
	in_use_ = out_->renderer();
	device_ = out_->device();
	device1_ = out_->device1();
	context_ = out_->context();
	std::string chain_error;
	if (!chain_.init(device_.Get(), context_.Get(), &chain_error)) {
		releaseAll();
		if (error)
			*error = chain_error;
		return false;
	}
	if (detectionWanted())
		startDetector(); // compiled ahead for the new device
	if (adaptive_wanted_)
		startGenerator(); // compiled ahead; the textures come with the first ring
	return true;
}

bool D3D11Presenter::openRing(const RingInfo &ring, std::string *error)
{
	if (!out_)
		return Fail(error, "The output is not built", E_FAIL);
	// Everything is opened into temporaries first: a ring that does not open leaves the current one.
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> opened;
	for (uint32_t i = 0; i < kRingSlots; ++i) {
		if (!ring.handles[i])
			return Fail(error, "The frame ring has no shared texture", E_INVALIDARG);
		std::string text;
		const bool on_d3d12 = in_use_.load() == Renderer::D3D12;
		const bool opened_ok =
			on_d3d12 && fail_point_ == RendererFailPoint::Frames
				? Fail(&text, "The capture's frames could not be opened on Direct3D 12: a check made it fail", E_FAIL)
				: out_->openShared(static_cast<HANDLE>(ring.handles[i]), &opened[i], &text);
		if (!opened_ok) {
			if (on_d3d12) {
				// A new Direct3D 12 device cannot open them either: the output is built again on Direct3D 11 (plan decisions
				// 2 and 3).
				frames_failed_on_d3d12_ = true;
				rebuild_needed_ = true;
				noteRendererFallback(Renderer::D3D12, text);
			}
			if (error)
				*error = text;
			return false;
		}
	}
	ComPtr<ID3D11Texture2D> frame;
	ComPtr<ID3D11ShaderResourceView> frame_view;
	const bool new_size = !frame_ || frame_w_ != ring.width || frame_h_ != ring.height;
	if (new_size) {
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = ring.width;
		td.Height = ring.height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		HRESULT hr = device_->CreateTexture2D(&td, nullptr, &frame);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture", hr);
		hr = device_->CreateShaderResourceView(frame.Get(), nullptr, &frame_view);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture view", hr);
	}
	ring_ = std::move(opened);
	if (new_size) {
		frame_ = std::move(frame);
		frame_view_ = std::move(frame_view);
		frame_w_ = ring.width;
		frame_h_ = ring.height;
		have_frame_ = false;
		previous_ = OwnTexture{};
		have_previous_ = false;
		previous_error_.clear();
		adaptive_view_ = nullptr; // it pointed at textures of the old size
		adaptive_raw_ = nullptr;
		size_build_pending_ = true; // finishRingOpen, after the producer's lock is released
	}
	return true;
}

void D3D11Presenter::finishRingOpen()
{
	if (!size_build_pending_)
		return;
	size_build_pending_ = false;
	if (detectionWanted())
		ensurePrevious(&previous_error_); // without the copy nothing is compared; the next size tries again
	if (adaptive_wanted_) {
		std::string text;
		if (!buildAdaptive(&text)) {
			adaptive_wanted_ = false;
			adaptive_error_ = text;
			stopAdaptive();
		}
	}
	if (fg_wanted_) {
		std::string text;
		if (!buildGeneration(&text)) {
			fg_wanted_ = false;
			fg_error_ = text;
		}
	}
}

bool D3D11Presenter::acquire(uint32_t slot)
{
	if (slot >= kRingSlots || !ring_[slot] || !frame_)
		return false;
	out_->beginShared(ring_[slot].Get());
	context_->CopyResource(frame_.Get(), ring_[slot].Get());
	out_->endShared(ring_[slot].Get());
	have_frame_ = true;
	++acquired_;
	if (detectionWanted())
		queueComparison();
	display_frames_ = 1;
	between_view_.Reset();
	if (frc_ && frc_->running()) {
		// The converter keeps the last frames: it reads copies that are not overwritten for three frames.
		ID3D11Texture2D *input = fg_inputs_[fg_next_++ % fg_inputs_.size()].Get();
		context_->CopyResource(input, frame_.Get());
		constexpr int64_t kStep = 333333; // AMF only needs rising times; the pacer sets the real display time
		ID3D11Texture2D *between = nullptr;
		std::string text;
		if (frc_->process(input, fg_pts_, kStep, &between, &text)) {
			fg_pts_ += kStep;
			if (between && SUCCEEDED(device_->CreateShaderResourceView(between, nullptr, &between_view_)))
				display_frames_ = 2;
		} else {
			fg_error_ = text;
			fg_wanted_ = false;
			stopGeneration();
		}
	}
	return true;
}

bool D3D11Presenter::setFrameGeneration(bool on, std::string *error)
{
	fg_error_.clear();
	if (!on) {
		fg_wanted_ = false;
		stopGeneration();
		return true;
	}
	fg_wanted_ = true;
	if (!frame_w_)
		return true; // built when the first ring opens and the frame size is known
	if (!buildGeneration(error)) {
		fg_error_ = error ? *error : std::string("Frame generation could not start.");
		fg_wanted_ = false;
		return false;
	}
	return true;
}

bool D3D11Presenter::buildGeneration(std::string *error)
{
	stopGeneration();
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the probe's inputs
	for (auto &texture : fg_inputs_) {
		const HRESULT hr = device_->CreateTexture2D(&td, nullptr, &texture);
		if (FAILED(hr)) {
			stopGeneration();
			return Fail(error, "Could not create a frame generation texture", hr);
		}
	}
	auto frc = std::make_unique<AmfFrc>();
	if (!frc->init(device_.Get(), frame_w_, frame_h_, error)) {
		fg_error_ = error ? *error : std::string();
		stopGeneration();
		return false;
	}
	frc_ = std::move(frc);
	fg_next_ = 0;
	fg_pts_ = 0;
	return true;
}

void D3D11Presenter::stopGeneration()
{
	between_view_.Reset();
	frc_.reset();
	for (auto &texture : fg_inputs_)
		texture.Reset();
	display_frames_ = 1;
}

namespace {

// The choice with Bilinear in place of its filter: what is drawn when that filter cannot be.
ScalingChoice BilinearInstead(const ScalingChoice &choice)
{
	ScalingChoice c = choice;
	c.filter = ScalingFilter::Bilinear;
	c.sharpness = 0;
	return c;
}

} // namespace

void D3D11Presenter::noteScalingFailure(ScalingFilter filter, const std::string &text)
{
	if (!text.empty())
		scaling_failures_.emplace_back(filter, text);
}

bool D3D11Presenter::takeScalingFailure(ScalingFilter *filter, std::string *text)
{
	if (scaling_failures_.empty())
		return false;
	*filter = scaling_failures_.front().first;
	*text = scaling_failures_.front().second;
	scaling_failures_.erase(scaling_failures_.begin());
	return true;
}

void D3D11Presenter::prepareScaling(ScalingFilter chosen)
{
	// The chosen filter, and Lanczos, which stands in for a filter that only enlarges while the picture is drawn smaller
	// than the capture (Anime4K and xBR use it for their last step too).
	chain_.prepareAhead(chosen);
	if (!FilterInfo(chosen).can_shrink)
		chain_.prepareAhead(ScalingFilter::Lanczos);
}

void D3D11Presenter::setRepeatDetection(bool on)
{
	repeat_wanted_ = on;
	previous_error_.clear();
	if (!detectionWanted()) {
		releaseDetector();
		previous_ = OwnTexture{};
		have_previous_ = false;
		abandonComparisons(); // the detector goes
		return;
	}
	if (device_) {
		startDetector();
		ensurePrevious(&previous_error_); // without the copy nothing is compared
	}
}

void D3D11Presenter::startGenerator()
{
	generator_.start(device_.Get(), context_.Get()); // nothing new when started for this device already
	generator_started_ = true;
}

void D3D11Presenter::startDetector()
{
	detector_release_due_ = false;
	detector_.start(device_.Get(), context_.Get());
	detector_started_ = true;
}

// The generator's release never waits (plan 11): a build still being compiled finishes on the shared compile worker. One that
// was never started holds nothing and is left alone.
void D3D11Presenter::releaseGenerator()
{
	if (!generator_started_)
		return;
	generator_.release();
	generator_started_ = false;
}

// A release while the detector's shader is neither built nor failed (it is being compiled) waits until it is: the output
// thread does not wait for the compiler. One that was never started holds nothing and is left alone.
void D3D11Presenter::releaseDetector()
{
	detector_release_due_ = false;
	if (!detector_started_)
		return;
	if (detector_.ready() || !detector_.error().empty()) {
		detector_.release();
		detector_started_ = false;
	} else {
		detector_release_due_ = true;
	}
}

void D3D11Presenter::releaseFinishedCompiles()
{
	if (detector_release_due_ && (detector_.ready() || !detector_.error().empty())) {
		detector_.release();
		detector_started_ = false;
		detector_release_due_ = false;
	}
}

std::string D3D11Presenter::repeatError() const
{
	if (!detectionWanted())
		return std::string();
	return previous_error_.empty() ? detector_.error() : previous_error_;
}

void D3D11Presenter::queueComparison()
{
	freeTakenSlot();
	PendingPicture p;
	p.picture = acquired_;
	// With Adaptive the picture waits for its result in a provisional slot of the history: the next acquire() overwrites the
	// frame texture before the result is known.
	if (adaptiveReady()) {
		p.slot = freeSlot();
		if (p.slot >= 0) {
			context_->CopyResource(slots_[(size_t)p.slot].texture.Get(), frame_.Get());
			slot_state_[(size_t)p.slot] = SlotState::Provisional;
		}
	}
	if (detector_.ready() && previous_.texture) {
		if (have_previous_) {
			// At most kMaxPending results are pending: one more waits for the oldest (the graphics card is that far behind).
			while (detector_.pending() >= RepeatDetector::kMaxPending && waitForOldestComparison()) {
			}
			p.issued = detector_.issue(frame_view_.Get(), previous_.srv.Get(), frame_w_, frame_h_);
		}
		// The comparison above reads the previous picture before this copy replaces it: commands run in order.
		context_->CopyResource(previous_.texture.Get(), frame_.Get());
		have_previous_ = true;
	}
	p.done = !p.issued; // nothing compared: a new frame, known at once
	pending_.push_back(p);
}

bool D3D11Presenter::waitForOldestComparison()
{
	for (PendingPicture &p : pending_) {
		if (p.done)
			continue;
		BlockDiffFigures figures;
		const RepeatDetector::Poll got = detector_.poll(&figures, true);
		p.done = true;
		p.compared = got == RepeatDetector::Poll::Ready;
		p.figures = figures;
		return true;
	}
	return false;
}

void D3D11Presenter::abandonComparisons()
{
	// Their results are still given (nothing compared), so that every picture acquired is accounted for once.
	for (PendingPicture &p : pending_) {
		if (!p.done) {
			p.done = true;
			p.compared = false;
		}
		p.slot = -1;
	}
}

bool D3D11Presenter::takeRepeatResult(RepeatResult *result)
{
	freeTakenSlot();
	if (pending_.empty())
		return false;
	PendingPicture &p = pending_.front();
	if (!p.done) {
		BlockDiffFigures figures;
		const RepeatDetector::Poll got = detector_.poll(&figures, false);
		if (got == RepeatDetector::Poll::Pending)
			return false;
		p.done = true;
		p.compared = got == RepeatDetector::Poll::Ready;
		p.figures = figures;
	}
	result->picture = p.picture;
	result->compared = p.compared;
	result->figures = p.figures;
	taken_slot_ = p.slot; // kept by keepNewFrame, or free again at the next take or acquire
	pending_.pop_front();
	return true;
}

uint32_t D3D11Presenter::repeatPending() const
{
	uint32_t n = 0;
	for (const PendingPicture &p : pending_)
		if (!p.done)
			++n;
	return n;
}

int D3D11Presenter::freeSlot() const
{
	for (std::size_t i = 0; i < kAdaptiveSlots; ++i)
		// The slot the current decision shows (a real frame) stays as it is until the next decision, also when it has just
		// left the history: the presents between two decisions draw it again.
		if (slot_state_[i] == SlotState::Free && slots_[i].texture && (int)i != taken_slot_ && slots_[i].texture.Get() != adaptive_raw_)
			return (int)i;
	return -1;
}

int D3D11Presenter::slotOf(uint64_t id) const
{
	for (std::size_t i = 0; i < kAdaptiveSlots; ++i)
		if (slot_state_[i] == SlotState::Kept && slot_ids_[i] == id)
			return (int)i;
	return -1;
}

void D3D11Presenter::freeTakenSlot()
{
	if (taken_slot_ >= 0 && slot_state_[(size_t)taken_slot_] == SlotState::Provisional)
		slot_state_[(size_t)taken_slot_] = SlotState::Free;
	taken_slot_ = -1;
}

void D3D11Presenter::clearSlots()
{
	slot_state_.fill(SlotState::Free);
	slot_ids_ = {};
	taken_slot_ = -1;
	for (PendingPicture &p : pending_)
		p.slot = -1;
}

bool D3D11Presenter::ensurePrevious(std::string *error)
{
	if (!device_ || !frame_w_)
		return true; // made when the first ring opens and the frame size is known
	if (previous_.texture)
		return true;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &previous_.texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(previous_.texture.Get(), nullptr, &previous_.srv);
	if (FAILED(hr)) {
		previous_ = OwnTexture{};
		return Fail(error, "Could not create the copy of the previous picture", hr);
	}
	have_previous_ = false;
	return true;
}

std::string D3D11Presenter::frameGenerationError() const
{
	if (!fg_error_.empty())
		return fg_error_;
	if (!adaptive_error_.empty())
		return adaptive_error_;
	if (adaptive_wanted_ && !generator_.error().empty())
		return "The frame generator could not be built: " + generator_.error();
	if (adaptive_wanted_ && !detector_.error().empty())
		return "The repeat detection could not be built: " + detector_.error();
	return std::string();
}

void D3D11Presenter::setAdaptive(bool on)
{
	adaptive_error_.clear();
	if (!on) {
		adaptive_wanted_ = false;
		stopAdaptive();
		return;
	}
	// On already, unless its generator or detector could not be built: then asking again builds them again (as a scaling
	// filter that failed is tried again after a rebuild of the output).
	const bool failed = !generator_.error().empty() || !detector_.error().empty();
	if (adaptive_wanted_ && !failed)
		return;
	adaptive_wanted_ = true;
	std::string text;
	if (!buildAdaptive(&text)) {
		adaptive_error_ = text;
		adaptive_wanted_ = false;
		stopAdaptive();
	}
}

bool D3D11Presenter::buildAdaptive(std::string *error)
{
	if (!device_)
		return true; // built by init() and the first ring
	// One that failed is released first, so that start() builds it again.
	if (!generator_.error().empty())
		releaseGenerator();
	if (!detector_.error().empty())
		releaseDetector();
	startGenerator();
	startDetector();
	if (!frame_w_)
		return true; // the textures come with the first ring, when the frame size is known
	if (!generator_.resize(frame_w_, frame_h_, error) || !ensurePrevious(error))
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	clearSlots();
	for (OwnTexture &t : slots_) {
		t = OwnTexture{};
		HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t.texture);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv);
		if (FAILED(hr))
			return Fail(error, "Could not create a texture of the frame history", hr);
	}
	adaptive_view_ = nullptr;
	adaptive_raw_ = nullptr;
	++adaptive_epoch_;
	return true;
}

void D3D11Presenter::stopAdaptive()
{
	generator_.forgetPair(); // its last B is a slot texture: let go of it now
	releaseGenerator(); // at once: a build still running finishes on the shared compile worker
	clearSlots();
	for (OwnTexture &t : slots_)
		t = OwnTexture{};
	adaptive_view_ = nullptr;
	adaptive_raw_ = nullptr;
	if (!detectionWanted()) {
		releaseDetector();
		previous_ = OwnTexture{};
		have_previous_ = false;
		previous_error_.clear();
		abandonComparisons(); // the detector goes
	}
}

bool D3D11Presenter::adaptiveReady() const
{
	return adaptive_wanted_ && generator_.ready() && detector_.ready() && slots_[0].texture && previous_.texture;
}

bool D3D11Presenter::keepNewFrame(uint64_t id)
{
	if (!adaptiveReady() || taken_slot_ < 0)
		return false;
	const size_t slot = (size_t)taken_slot_;
	taken_slot_ = -1;
	slot_state_[slot] = SlotState::Kept;
	slot_ids_[slot] = id;
	// The newest kAdaptiveHistory are kept, as in the timeline: the oldest kept frame (the smallest id) leaves.
	std::size_t kept = 0;
	int oldest = -1;
	for (std::size_t i = 0; i < kAdaptiveSlots; ++i) {
		if (slot_state_[i] != SlotState::Kept)
			continue;
		++kept;
		if (oldest < 0 || slot_ids_[i] < slot_ids_[(size_t)oldest])
			oldest = (int)i;
	}
	if (kept > kAdaptiveHistory)
		slot_state_[(size_t)oldest] = SlotState::Free;
	if (probe_row_ >= 0)
		probeRow(slots_[slot].texture.Get(), id | kProbeFrameTag);
	return true;
}

bool D3D11Presenter::prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag)
{
	// The newest picture as it is, unless the decision names kept frames that are still in the history.
	adaptive_view_ = frame_view_.Get();
	adaptive_raw_ = frame_.Get();
	bool ok = show.kind == AdaptiveKind::Nothing;
	ID3D11Texture2D *shown = frame_.Get();
	const int slot_a = show.kind != AdaptiveKind::Nothing && adaptiveReady() ? slotOf(show.a) : -1;
	const int slot_b = slot_a >= 0 ? slotOf(show.b) : -1;
	if (slot_a >= 0 && slot_b >= 0) {
		const OwnTexture &a = slots_[(size_t)slot_a];
		const OwnTexture &b = slots_[(size_t)slot_b];
		if (show.kind == AdaptiveKind::Real) {
			adaptive_view_ = a.srv.Get();
			adaptive_raw_ = a.texture.Get();
			shown = adaptive_raw_;
			ok = true;
		} else {
			// One pair of motion fields per pair: the pair's key is the same for every frame made between them.
			const uint64_t pair_key = FrameGenerator::PairKey(show.a, show.b);
			if (generator_.makeFrame(a.srv.Get(), b.srv.Get(), pair_key, (float)show.t)) {
				adaptive_view_ = generator_.output();
				adaptive_raw_ = nullptr;
				shown = generator_.outputTexture();
				ok = true;
			}
		}
	}
	if (probe_tag && probe_row_ >= 0)
		probeRow(shown, probe_tag);
	return ok;
}

void D3D11Presenter::setRowProbe(int row)
{
	probe_row_ = row;
	if (row < 0)
		for (Probe &p : probes_)
			p.pending = false; // nobody reads them any more
}

void D3D11Presenter::probeRow(ID3D11Texture2D *source, uint64_t tag)
{
	if (probe_row_ < 0 || !source || (uint32_t)probe_row_ >= frame_h_)
		return;
	D3D11_TEXTURE2D_DESC desc;
	source->GetDesc(&desc);
	for (Probe &p : probes_) {
		if (p.pending)
			continue;
		if (!p.staging || p.format != desc.Format || p.width != desc.Width) {
			D3D11_TEXTURE2D_DESC sd = {};
			sd.Width = desc.Width;
			sd.Height = 1;
			sd.MipLevels = 1;
			sd.ArraySize = 1;
			sd.Format = desc.Format;
			sd.SampleDesc.Count = 1;
			sd.Usage = D3D11_USAGE_STAGING;
			sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			p.staging.Reset();
			if (FAILED(device_->CreateTexture2D(&sd, nullptr, &p.staging)))
				return;
			p.format = desc.Format;
			p.width = desc.Width;
		}
		const D3D11_BOX box = {0, (UINT)probe_row_, 0, desc.Width, (UINT)probe_row_ + 1, 1};
		context_->CopySubresourceRegion(p.staging.Get(), 0, 0, 0, 0, source, 0, &box);
		p.tag = tag;
		p.pending = true;
		return;
	}
	// Every probe still waits for its read-back: this row is not read.
}

bool D3D11Presenter::takeRowProbe(RowProbe *probe)
{
	for (Probe &p : probes_) {
		if (!p.pending)
			continue;
		D3D11_MAPPED_SUBRESOURCE mapped;
		const HRESULT hr = context_->Map(p.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
		if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
			continue;
		p.pending = false;
		if (FAILED(hr))
			continue;
		probe->tag = p.tag;
		probe->edge_x = RisingEdge(static_cast<const uint8_t *>(mapped.pData), p.width, 1, kBarLevel);
		context_->Unmap(p.staging.Get(), 0);
		return true;
	}
	return false;
}

bool D3D11Presenter::present(const PresentParams &params)
{
	releaseFinishedCompiles();
	if (!out_ || !out_->beginFrame())
		return false;
	ID3D11RenderTargetView *target = out_->target();
	const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	context_->OMSetRenderTargets(1, &target, nullptr);
	context_->ClearRenderTargetView(target, black);
	if (have_frame_) {
		// The plan for this present (core/scaling.h); with Bilinear and the window's fit it is the draw of before
		// plan 7: the cropped picture fitted into the back buffer by the same shader.
		const Size frame_size{(int)frame_w_, (int)frame_h_};
		const Size back{(int)out_->width(), (int)out_->height()};
		ScalingPlan plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, params.scaling);
		ID3D11ShaderResourceView *view = params.adaptive && adaptive_view_      ? adaptive_view_
						 : params.generated && between_view_ ? between_view_.Get()
										     : frame_view_.Get();
		chain_.failForCheck(params.scaling_fail_for_check);
		chain_.setTiming(params.scaling_timing);
		std::string failure;
		switch (chain_.stateOf(plan.used, &failure)) {
		case ScalingChain::State::Ready:
			break;
		case ScalingChain::State::Pending:
			// Its shaders are being compiled ahead (or a fallback's Lanczos was not asked for yet): Bilinear meanwhile. The
			// present never waits for a compiler.
			chain_.prepareAhead(plan.used);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
			break;
		case ScalingChain::State::Failed:
			// The filter cannot be built: Bilinear is drawn, the setting is kept, the stage logs the reason once (not when the
			// device was removed or reset: the rebuild that follows builds the filter again).
			if (!chain_.deviceRemoved())
				noteScalingFailure(plan.used, failure);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
			break;
		}
		failure.clear();
		if (!chain_.draw(view, frame_size, plan, target, &failure) && plan.used != ScalingFilter::Bilinear) {
			// A device that was removed or reset fails every draw: that is no reason to tell the user the filter could
			// not be started (the present's own failure leads to the rebuild, and the chain tries the filter again).
			if (!chain_.deviceRemoved())
				noteScalingFailure(plan.used, failure.empty() ? "The filter's draw failed." : failure);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
			chain_.draw(view, frame_size, plan, target, &failure);
		}
		scaling_used_ = plan.used;
		scaling_fell_back_ = plan.fell_back;
	}
	captured_.Reset();
	if (params.capture) {
		// Before Present: a flip-model back buffer is undefined afterwards.
		ID3D11Texture2D *back = out_->backBuffer();
		D3D11_TEXTURE2D_DESC desc;
		back->GetDesc(&desc);
		desc.BindFlags = 0;
		desc.MiscFlags = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &captured_)))
			context_->CopyResource(captured_.Get(), back);
	}
	captured_raw_.Reset();
	// The frame shown as the capture source delivered it: with Adaptive the kept frame the present shows (a screenshot is
	// served only at a present of a real frame), otherwise (or when nothing was prepared) the copy this presenter draws from.
	ID3D11Texture2D *raw_source = params.adaptive && adaptive_view_ ? adaptive_raw_ : frame_.Get();
	if (params.capture_raw && have_frame_ && raw_source) {
		D3D11_TEXTURE2D_DESC desc;
		raw_source->GetDesc(&desc);
		desc.BindFlags = 0;
		desc.MiscFlags = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &captured_raw_)))
			context_->CopyResource(captured_raw_.Get(), raw_source);
	}
	const bool tear = !params.vsync && out_->tearing();
	const HRESULT hr = out_->present(params.vsync ? 1 : 0, tear ? DXGI_PRESENT_ALLOW_TEARING : 0);
	occluded_ = hr == DXGI_STATUS_OCCLUDED;
	UINT count = 0;
	// S_FALSE: nothing was presented (Direct3D 10, a wait that ran out): the count is unknown, so the stage does not record the
	// previous one a second time.
	last_present_count_ = SUCCEEDED(hr) && hr != S_FALSE && SUCCEEDED(out_->swapChain()->GetLastPresentCount(&count)) ? count : 0;
	return SUCCEEDED(hr);
}

bool D3D11Presenter::readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height)
{
	if (!captured_)
		return false;
	D3D11_TEXTURE2D_DESC desc;
	captured_->GetDesc(&desc);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(captured_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
		captured_.Reset();
		return false;
	}
	const size_t row = (size_t)desc.Width * 4;
	bgra->resize(row * desc.Height);
	for (UINT y = 0; y < desc.Height; ++y)
		std::memcpy(bgra->data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y,
			    row);
	context_->Unmap(captured_.Get(), 0);
	captured_.Reset();
	*width = desc.Width;
	*height = desc.Height;
	return true;
}

bool D3D11Presenter::readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height)
{
	if (!captured_raw_)
		return false;
	D3D11_TEXTURE2D_DESC desc;
	captured_raw_->GetDesc(&desc);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(captured_raw_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
		captured_raw_.Reset();
		return false;
	}
	const size_t row = (size_t)desc.Width * 4;
	bgra->resize(row * desc.Height);
	for (UINT y = 0; y < desc.Height; ++y) {
		uint8_t *to = bgra->data() + row * y;
		std::memcpy(to, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y, row);
		for (size_t x = 3; x < row; x += 4)
			to[x] = 0xFF; // opaque: the capture source's alpha is not a picture
	}
	context_->Unmap(captured_raw_.Get(), 0);
	captured_raw_.Reset();
	*width = desc.Width;
	*height = desc.Height;
	return true;
}

bool D3D11Presenter::resize(uint32_t width, uint32_t height)
{
	if (!out_)
		return false;
	if (!width || !height)
		return true;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	return out_->resize(width, height);
}

bool D3D11Presenter::waitForPace(uint32_t timeout_ms)
{
	const HANDLE waitable = out_ ? out_->waitable() : nullptr;
	if (waitable)
		return WaitForSingleObjectEx(waitable, timeout_ms, FALSE) != WAIT_TIMEOUT;
	return true;
}

bool D3D11Presenter::pollDisplayed(DisplayedPresent *shown)
{
	// The statistics describe the newest present that has been shown: PresentCount is its count and
	// SyncQPCTime the vertical blank it was shown at (measured here: they change together, once per shown
	// present, and SyncRefreshCount equals PresentRefreshCount). A failure (statistics disjoint or not
	// available yet) means nothing new.
	DXGI_FRAME_STATISTICS fs = {};
	IDXGISwapChain1 *swap = out_ ? out_->swapChain() : nullptr;
	if (!swap || FAILED(swap->GetFrameStatistics(&fs)) || fs.SyncQPCTime.QuadPart <= 0)
		return false;
	if (fs.PresentCount == last_displayed_count_)
		return false;
	last_displayed_count_ = fs.PresentCount;
	shown->present_count = fs.PresentCount;
	shown->display_ns = QpcToNs(fs.SyncQPCTime.QuadPart);
	return true;
}

bool D3D11Presenter::readPixel(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	if (!frame_ || !have_frame_ || x >= frame_w_ || y >= frame_h_)
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = 1;
	td.Height = 1;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
	context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, frame_.Get(), 0, &box);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(bgra, mapped.pData, 4);
	context_->Unmap(staging.Get(), 0);
	return true;
}

} // namespace yavcu
