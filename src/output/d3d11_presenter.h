// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <utility>
#include <vector>
#include "output/amf_frc.h"
#include "output/frame_generator.h"
#include "output/output_device.h"
#include "output/presenter.h"
#include "output/repeat_detector.h"
#include "output/scaling_chain.h"

namespace yavcu {

class D3D11Presenter final : public IPresenter {
public:
	explicit D3D11Presenter(uint32_t adapter = 0) : adapter_(adapter) {}
	~D3D11Presenter() override { releaseAll(); } // the generators go before the device members
	bool init(void *hwnd, std::string *error) override;
	bool openRing(const RingInfo &ring, std::string *error) override;
	void finishRingOpen() override;
	bool acquire(uint32_t slot) override;
	bool present(const PresentParams &params) override;
	bool resize(uint32_t width, uint32_t height) override;
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override;
	bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool setFrameGeneration(bool on, std::string *error) override;
	bool frameGenerationOn() const override { return frc_ && frc_->running(); }
	std::string frameGenerationError() const override;
	uint32_t displayFrames() const override { return display_frames_; }
	bool waitForPace(uint32_t timeout_ms) override;
	bool pollDisplayed(DisplayedPresent *shown) override;
	uint32_t lastPresentCount() const override { return last_present_count_.load(); }
	bool occluded() const override { return occluded_; }
	double lastGenerateMs() const override { return frc_ ? frc_->lastProcessMs() : 0.0; }
	const char *apiName() const override { return RendererName(in_use_.load()); }
	void setRenderer(Renderer wanted) override
	{
		wanted_ = wanted;
		frames_failed_on_d3d12_ = false; // chosen anew: Direct3D 12 is tried again (plan decision 4)
	}
	bool takeRendererFallback(std::string *reason, Renderer *failed = nullptr) override;
	bool takeRebuildNeeded() override;
	void failRendererForCheck(RendererFailPoint point) override { fail_point_ = point; }
	Renderer rendererInUse() const override { return in_use_.load(); }
	ScalingFilter scalingFilterUsed() const override { return scaling_used_; }
	bool scalingFellBack() const override { return scaling_fell_back_; }
	bool takeScalingTime(ScalingFilter *filter, double *ms) override { return chain_.takeGpuTime(filter, ms); }
	bool takeScalingFailure(ScalingFilter *filter, std::string *text) override;
	void prepareScaling(ScalingFilter chosen) override;
	void setRepeatDetection(bool on) override;
	bool takeRepeatResult(RepeatResult *result) override;
	uint32_t repeatPending() const override;
	uint64_t lastAcquireSerial() const override { return acquired_; }
	std::string repeatError() const override;
	void setAdaptive(bool on) override;
	bool adaptiveReady() const override;
	uint32_t adaptiveEpoch() const override { return adaptive_epoch_; }
	bool keepNewFrame(uint64_t id) override;
	bool prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag) override;
	void setGeneratorTiming(bool on) override { generator_.setTiming(on); }
	bool takeGeneratorTime(double *ms, bool *new_pair) override { return generator_.takeGpuTime(ms, new_pair); }
	// The one generator serves Direct3D 11, 12 and 10: those are output devices under this presenter.
	void setGeneratorQuality(const GeneratorQuality &quality) override { generator_.setQuality(quality); }
	void setRowProbe(int row) override;
	bool takeRowProbe(RowProbe *probe) override;
	void *paceHandle() const override { return out_ ? out_->waitable() : nullptr; }
	bool tearingAllowed() const override { return tearing_allowed_.load(); }
	uint64_t scalingTexturesMade() const override { return chain_.texturesMade(); }

private:
	void releaseAll();
	// Takes the new device's interfaces and builds what lives on it (the scaling chain, the compiles ahead). On failure
	// everything is released and *error says why.
	bool adoptDevice(std::unique_ptr<IOutputDevice> device, std::string *error);
	bool buildGeneration(std::string *error);
	void stopGeneration();

	std::unique_ptr<AmfFrc> frc_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 3> fg_inputs_; // copies the converter reads
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> between_view_;   // the in-between frame of the last acquire
	uint32_t fg_next_ = 0;
	int64_t fg_pts_ = 0;
	uint32_t display_frames_ = 1;
	bool fg_wanted_ = false; // survives a rebuild of the device: the generator is built again
	std::string fg_error_;

	// A texture of the presenter's own with its view.
	struct OwnTexture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
	};
	// Repeat detection (plan 8): wanted by a check, or by Adaptive; both survive a rebuild of the device.
	bool detectionWanted() const { return repeat_wanted_ || adaptive_wanted_; }
	// The copy of the previous picture, at the frame's size (made when detection is wanted and the size is known).
	bool ensurePrevious(std::string *error);
	RepeatDetector detector_;
	OwnTexture previous_;
	bool have_previous_ = false;
	bool size_build_pending_ = false; // openRing opened a new size: finishRingOpen builds its history and generators
	bool repeat_wanted_ = false;
	std::string previous_error_; // why the copy of the previous picture could not be made
	// The pictures acquired while detection is wanted whose results have not been taken yet, oldest first: each with its
	// comparison (issued: pending in the detector until done) and, with Adaptive, its provisional slot (-1: none).
	struct PendingPicture {
		uint64_t picture = 0;
		bool issued = false;
		bool done = false;
		bool compared = false;
		BlockDiffFigures figures;
		int slot = -1;
	};
	std::deque<PendingPicture> pending_;
	uint64_t acquired_ = 0; // successful acquire() calls (RepeatResult::picture)
	void queueComparison(); // acquire(): the new picture's comparison and provisional slot
	bool waitForOldestComparison(); // the oldest issued picture done, waiting for its result; false when none is pending
	void abandonComparisons();      // the detector goes: the pending pictures are done, with nothing compared

	// The detector's release() waits for a running compile. So that the output thread never waits for a compiler, a release
	// of it asked for while it may be compiling happens once its compile has ended (releaseFinishedCompiles, at each present);
	// a start in between keeps it. The generator's release() never waits (plan 11: its build runs on the shared compile
	// worker and finishes there alone), so it is released at once. releaseAll() releases both at once (their device goes).
	void startGenerator();
	void startDetector();
	void releaseGenerator();
	void releaseDetector();
	void releaseFinishedCompiles();
	bool generator_started_ = false; // started since its last release (a release of one never started frees nothing)
	bool detector_started_ = false;
	bool detector_release_due_ = false;

	// Adaptive (plan 8): the generator, the history of new frames, the picture of the last prepareAdaptive.
	bool buildAdaptive(std::string *error); // the textures for the frame size; the shaders are compiled ahead
	void stopAdaptive();
	void probeRow(ID3D11Texture2D *source, uint64_t tag);
	FrameGenerator generator_;
	// The history's textures: the kept new frames (at most kAdaptiveHistory, by id), the provisional pictures whose repeat
	// result is pending, the picture of the last result taken until keepNewFrame keeps it (or the next take frees it), and the
	// real frame still shown by the current decision after it left the history (freeSlot does not hand it out).
	static constexpr std::size_t kAdaptiveSlots = kAdaptiveHistory + RepeatDetector::kMaxPending + 2;
	enum class SlotState : uint8_t { Free, Provisional, Kept };
	std::array<OwnTexture, kAdaptiveSlots> slots_;
	std::array<SlotState, kAdaptiveSlots> slot_state_{};
	std::array<uint64_t, kAdaptiveSlots> slot_ids_{}; // the frame id of a kept slot
	int taken_slot_ = -1;                             // the provisional slot of the last result taken
	int freeSlot() const;                             // -1 when none
	int slotOf(uint64_t id) const;                    // the kept slot of frame `id`; -1 when it is not kept
	void freeTakenSlot();                             // the last result taken was not kept: its slot is free again
	void clearSlots();                                // every slot free; the pending pictures lose theirs
	ID3D11ShaderResourceView *adaptive_view_ = nullptr; // not owned: a history view, the generator's output or frame_view_
	ID3D11Texture2D *adaptive_raw_ = nullptr;           // the real frame it shows (screenshots); null for a made frame
	bool adaptive_wanted_ = false;                      // survives a rebuild of the device: built again with the first ring
	std::string adaptive_error_;
	uint32_t adaptive_epoch_ = 0;
	struct Probe {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> staging; // one row
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		UINT width = 0;
		uint64_t tag = 0;
		bool pending = false;
	};
	std::array<Probe, 16> probes_;
	int probe_row_ = -1;

	// Scaling: the chain owns the bilinear shader of before plan 7 and every filter. Released before the device.
	ScalingChain chain_;
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	std::vector<std::pair<ScalingFilter, std::string>> scaling_failures_; // reported by present(), taken by takeScalingFailure
	void noteScalingFailure(ScalingFilter filter, const std::string &text);

	// The device and the swap chain (plan 16); the three interfaces below are the presenter's own references to its device.
	uint32_t adapter_ = 0; // the DXGI index every output device is made on (plan 23)
	std::unique_ptr<IOutputDevice> out_;
	std::atomic<bool> tearing_allowed_{false}; // out_->tearing() of the device adopted, for tearingAllowed()
	Renderer wanted_ = Renderer::D3D11;              // the renderer the next init builds (setRenderer)
	// The renderer of the device last adopted (adoptDevice), set before the scaling chain is built on it, so after an init that
	// failed there it names the renderer that was tried; read from any thread (plan decision 7).
	std::atomic<Renderer> in_use_{Renderer::D3D11};
	// Plan 16: the fallback. The frames would not open on Direct3D 12: Direct3D 11 until the renderer is chosen again (plan
	// decision 2). A fallback waits here until the stage takes it.
	void noteRendererFallback(Renderer failed, const std::string &reason); // failed: the renderer that could not be used
	bool frames_failed_on_d3d12_ = false;
	bool rebuild_needed_ = false;
	bool fallback_pending_ = false;
	Renderer fallback_failed_ = Renderer::D3D12; // the renderer that failed, with fallback_reason_
	std::string fallback_reason_;
	RendererFailPoint fail_point_ = RendererFailPoint::None;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	UINT last_displayed_count_ = 0; // PresentCount of the last reported display time
	// The swap chain's count of the last successful present(); 0: unknown. Atomic: a check reads it from another thread.
	std::atomic<UINT> last_present_count_{0};
	bool occluded_ = false; // the last present's DXGI_STATUS_OCCLUDED (output thread)
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kRingSlots> ring_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frame_view_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_; // staging copy of the back buffer (checks, screenshots)
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_raw_; // staging copy of the frame shown (screenshots)
	uint32_t frame_w_ = 0;
	uint32_t frame_h_ = 0;
	bool have_frame_ = false;
};

} // namespace yavcu
