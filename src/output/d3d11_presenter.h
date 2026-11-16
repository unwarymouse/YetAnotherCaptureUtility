// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <array>
#include <memory>
#include <utility>
#include <vector>
#include "output/amf_frc.h"
#include "output/presenter.h"
#include "output/repeat_detector.h"
#include "output/scaling_chain.h"

namespace yavcu {

class D3D11Presenter final : public IPresenter {
public:
	~D3D11Presenter() override { releaseAll(); } // the generator goes before the device members
	bool init(void *hwnd, std::string *error) override;
	bool openRing(const RingInfo &ring, std::string *error) override;
	bool acquire(uint32_t slot) override;
	bool present(const PresentParams &params) override;
	bool resize(uint32_t width, uint32_t height) override;
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override;
	bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool setFrameGeneration(bool on, std::string *error) override;
	bool frameGenerationOn() const override { return frc_ && frc_->running(); }
	std::string frameGenerationError() const override { return fg_error_; }
	uint32_t displayFrames() const override { return display_frames_; }
	bool waitForPace(uint32_t timeout_ms) override;
	bool pollDisplayed(DisplayedPresent *shown) override;
	uint32_t lastPresentCount() const override { return last_present_count_; }
	double lastGenerateMs() const override { return frc_ ? frc_->lastProcessMs() : 0.0; }
	const char *apiName() const override { return "Direct3D 11"; }
	ScalingFilter scalingFilterUsed() const override { return scaling_used_; }
	bool scalingFellBack() const override { return scaling_fell_back_; }
	bool takeScalingTime(ScalingFilter *filter, double *ms) override { return chain_.takeGpuTime(filter, ms); }
	bool takeScalingFailure(ScalingFilter *filter, std::string *text) override;
	void prepareScaling(ScalingFilter chosen) override;
	void setRepeatDetection(bool on) override;
	bool repeatFigures(BlockDiffFigures *figures) override;
	std::string repeatError() const override;

private:
	void releaseAll();
	bool createTarget();
	bool buildGeneration(std::string *error);
	void stopGeneration();

	// A texture of the presenter's own with its view.
	struct OwnTexture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
	};
	// Repeat detection (plan 8): wanted by a check, survives a rebuild of the device.
	bool detectionWanted() const { return repeat_wanted_; }
	// The copy of the previous picture, at the frame's size (made when detection is wanted and the size is known).
	bool ensurePrevious(std::string *error);
	RepeatDetector detector_;
	OwnTexture previous_;
	bool have_previous_ = false;
	bool repeat_wanted_ = false;
	bool repeat_compared_ = false;
	std::string previous_error_; // why the copy of the previous picture could not be made
	BlockDiffFigures repeat_figures_;

	std::unique_ptr<AmfFrc> frc_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 3> fg_inputs_; // copies the converter reads
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> between_view_;   // the in-between frame of the last acquire
	uint32_t fg_next_ = 0;
	int64_t fg_pts_ = 0;
	uint32_t display_frames_ = 1;
	bool fg_wanted_ = false; // survives a rebuild of the device: the generator is built again
	std::string fg_error_;

	// Scaling: the chain owns the bilinear shader of before plan 7 and every filter. Released before the device.
	ScalingChain chain_;
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	std::vector<std::pair<ScalingFilter, std::string>> scaling_failures_; // reported by present(), taken by takeScalingFailure
	void noteScalingFailure(ScalingFilter filter, const std::string &text);

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<IDXGISwapChain2> swap2_;
	UINT last_displayed_count_ = 0; // PresentCount of the last reported display time
	UINT last_present_count_ = 0;   // the swap chain's count of the last successful present(); 0: unknown
	HANDLE waitable_ = nullptr; // owned: closed in releaseAll
	void setupPacing();         // latency 1 and the waitable handle; after creating or resizing the swap chain
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kRingSlots> ring_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frame_view_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_; // staging copy of the back buffer (checks, screenshots)
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_raw_; // staging copy of frame_ (screenshots)
	uint32_t frame_w_ = 0;
	uint32_t frame_h_ = 0;
	uint32_t back_w_ = 0;
	uint32_t back_h_ = 0;
	bool have_frame_ = false;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
};

} // namespace yavcu
