// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <clocale>
#include <cmath>
#include <limits>
#include <string>
#include "core/status_text.h"

using namespace yavcu;

TEST(status_to_screen_text)
{
	CHECK_EQ(ToScreenText(67.4, 100), std::string("To screen 67 ms"));
	CHECK_EQ(ToScreenText(67.6, 100), std::string("To screen 68 ms"));
	CHECK_EQ(ToScreenText(0.0, 0), std::string("To screen --"));
	CHECK_EQ(ToScreenText(50.0, 0), std::string("To screen --"));
	CHECK_EQ(ToScreenText(0.0, 10), std::string("To screen --"));
}

TEST(status_jitter_text)
{
	CHECK_EQ(ScreenJitterText(0.26, 50), std::string("Jitter 0.3 ms"));
	CHECK_EQ(ScreenJitterText(0.26, 3), std::string("Jitter 0.3 ms"));
	CHECK_EQ(ScreenJitterText(0.26, 2), std::string("Jitter --"));
	CHECK_EQ(ScreenJitterText(0.0, 50), std::string("Jitter 0.0 ms"));
}

TEST(status_capture_rate_text)
{
	CHECK_EQ(CaptureRateText(33333333), std::string("In 30.00 fps"));
	CHECK_EQ(CaptureRateText(16666667), std::string("In 60.00 fps"));
	CHECK_EQ(CaptureRateText(0), std::string("In --"));
}

TEST(status_monitor_text)
{
	CHECK_EQ(MonitorText(60.0), std::string("Monitor 60 Hz"));
	CHECK_EQ(MonitorText(59.94), std::string("Monitor 60 Hz"));
	CHECK_EQ(MonitorText(0.0), std::string("Monitor --"));
	CHECK_EQ(MonitorText(-1.0), std::string("Monitor --"));
}

TEST(status_scale_text)
{
	CHECK_EQ(ScaleText(1150, 1920), std::string("Scale 60 %"));
	CHECK_EQ(ScaleText(1920, 1920), std::string("Scale 100 %"));
	CHECK_EQ(ScaleText(0, 1920), std::string("Scale --"));
	CHECK_EQ(ScaleText(1150, 0), std::string("Scale --"));
}

TEST(status_generator_text)
{
	CHECK_EQ(GeneratorText(true, 1.5), std::string("Gen 1.5 ms"));
	CHECK_EQ(GeneratorText(false, 1.5), std::string("Gen off"));
}

TEST(status_audio_delay_text)
{
	CHECK_EQ(AudioDelayText(42), std::string("Audio +42 ms"));
	CHECK_EQ(AudioDelayText(-20), std::string("Audio -20 ms"));
	CHECK_EQ(AudioDelayText(0), std::string("Audio 0 ms"));
}

TEST(status_vsync_text)
{
	CHECK_EQ(VsyncText(true, false), std::string("VSync on"));
	CHECK_EQ(VsyncText(true, true), std::string("VSync on"));
	CHECK_EQ(VsyncText(false, false), std::string("VSync off"));
	CHECK_EQ(VsyncText(false, true), std::string("VSync on (frame gen)"));
}

TEST(status_crop_text)
{
	CHECK_EQ(CropText(0, 0, 0, 0), std::string("Crop off"));
	CHECK_EQ(CropText(0, 0, 256, 256), std::string("Crop T0 B0 L256 R256"));
	CHECK_EQ(CropText(1, 2, 3, 4), std::string("Crop T1 B2 L3 R4"));
}

TEST(status_late_and_unseen_text)
{
	CHECK_EQ(LateText(35), std::string("Late 35"));
	CHECK_EQ(LateText(0), std::string("Late 0"));
	CHECK_EQ(UnseenText(2, 100), std::string("Unseen 2"));
	CHECK_EQ(UnseenText(0, 100), std::string("Unseen 0"));
	CHECK_EQ(UnseenText(2, 0), std::string("Unseen --"));
	CHECK_EQ(UnseenText(0, 0), std::string("Unseen --"));
}

TEST(status_not_measurable_figures_print_no_figure)
{
	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	CHECK_EQ(ToScreenText(nan, 100), std::string("To screen --"));
	CHECK_EQ(ToScreenText(inf, 100), std::string("To screen --"));
	CHECK_EQ(ToScreenText(-5.0, 100), std::string("To screen --"));
	CHECK_EQ(ScreenJitterText(nan, 50), std::string("Jitter --"));
	CHECK_EQ(ScreenJitterText(inf, 50), std::string("Jitter --"));
	CHECK_EQ(ScreenJitterText(-0.5, 50), std::string("Jitter --"));
	CHECK_EQ(MonitorText(nan), std::string("Monitor --"));
	CHECK_EQ(MonitorText(inf), std::string("Monitor --"));
	CHECK_EQ(MonitorText(-60.0), std::string("Monitor --"));
	CHECK_EQ(GeneratorText(true, nan), std::string("Gen --"));
	CHECK_EQ(GeneratorText(true, inf), std::string("Gen --"));
	CHECK_EQ(GeneratorText(true, -1.0), std::string("Gen --"));
	CHECK_EQ(GeneratorText(false, nan), std::string("Gen off"));
}

TEST(status_huge_figures_are_clamped)
{
	CHECK_EQ(ToScreenText(1e30, 100), std::string("To screen 9999 ms"));
	CHECK_EQ(ToScreenText(10000.0, 100), std::string("To screen 9999 ms"));
	CHECK_EQ(ScreenJitterText(1e30, 50), std::string("Jitter 9999.0 ms"));
	CHECK_EQ(MonitorText(1e30), std::string("Monitor 9999 Hz"));
	CHECK_EQ(GeneratorText(true, 1e30), std::string("Gen 9999.0 ms"));
	CHECK_EQ(CaptureRateText(1), std::string("In 9999.00 fps"));
}

namespace {
// Puts the numeric locale back when the test ends, however it ends.
class NumericLocaleGuard {
public:
	NumericLocaleGuard() : before_(std::setlocale(LC_NUMERIC, nullptr)) {}
	~NumericLocaleGuard() { std::setlocale(LC_NUMERIC, before_.c_str()); }
	NumericLocaleGuard(const NumericLocaleGuard &) = delete;
	NumericLocaleGuard &operator=(const NumericLocaleGuard &) = delete;

private:
	std::string before_;
};
} // namespace

TEST(status_texts_do_not_depend_on_the_locale)
{
	const NumericLocaleGuard restore;
	if (!std::setlocale(LC_NUMERIC, "German_Germany.1252")) {
		std::printf("    note: the German locale cannot be set here; the locale assertions are skipped\n");
		return;
	}
	// The locale really has a decimal comma (so printf would have printed one).
	char probe[16];
	std::snprintf(probe, sizeof probe, "%.1f", 1.5);
	CHECK_EQ(std::string(probe), std::string("1,5"));
	CHECK_EQ(ScreenJitterText(0.26, 50), std::string("Jitter 0.3 ms"));
	CHECK_EQ(GeneratorText(true, 1.5), std::string("Gen 1.5 ms"));
	CHECK_EQ(CaptureRateText(33333333), std::string("In 30.00 fps"));
	CHECK_EQ(CaptureRateText(20000000), std::string("In 50.00 fps"));
	CHECK_EQ(ToScreenText(67.4, 100), std::string("To screen 67 ms"));
	CHECK_EQ(MonitorText(59.94), std::string("Monitor 60 Hz"));
	CHECK_EQ(ScaleText(1150, 1920), std::string("Scale 60 %"));
}

TEST(status_text_filter_figure)
{
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Fsr1, 0.4, 3) == "Filter FSR 1 0.4 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Bilinear, 0.04, 10) == "Filter Bilinear 0.0 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Anime4K, 1.26, 1) == "Filter Anime4K 1.3 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::SharpBilinear, 0.25, 1) == "Filter Sharp 0.3 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Nis, 0.5, 0) == "Filter NIS --");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Xbr, -1.0, 5) == "Filter xBR --");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Lanczos, 12345.0, 1) == "Filter Lanczos 9999.0 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::BilinearCas, 2.0, 4) == "Filter CAS 2.0 ms");
}

TEST(status_text_scaling_messages)
{
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::Fsr1) == "Scaling: AMD FSR 1");
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::BilinearCas) == "Scaling: Bilinear + CAS");
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::Bilinear) == "Scaling: Bilinear");
	CHECK(yavcu::SharpnessMessage(90, yavcu::ScalingFilter::Fsr1) == "Sharpness 90 for AMD FSR 1");
	CHECK(yavcu::SharpnessMessage(0, yavcu::ScalingFilter::Nis) == "Sharpness 0 for NVIDIA Image Scaling");
	CHECK(yavcu::ScaleFactorMessage(yavcu::ScaleMode::Fit, 300) == "Scale factor: fit the window");
	CHECK(yavcu::ScaleFactorMessage(yavcu::ScaleMode::Custom, 150) == "Scale factor 150 %");
}

TEST(status_text_screenshot_messages)
{
	CHECK(yavcu::ScreenshotSavedText("2026-11-15_14-30-05_raw.jpg") == "Screenshot saved: 2026-11-15_14-30-05_raw.jpg");
	CHECK(yavcu::ScreenshotsSavedText("2026-11-15_14-30-05_raw.jpg", "2026-11-15_14-30-05_processed.jpg") ==
	      "Screenshots saved: 2026-11-15_14-30-05_raw.jpg and 2026-11-15_14-30-05_processed.jpg");
	CHECK(yavcu::NoScreenshotPictureText() == "There is no picture to take a screenshot of.");
	CHECK(yavcu::ScreenshotFailureText("2026-11-15_14-30-05_raw.jpg", "the folder could not be made") ==
	      "The screenshot 2026-11-15_14-30-05_raw.jpg could not be saved: the folder could not be made");
}

TEST(status_text_key_messages)
{
	CHECK(yavcu::KeyChangedText("Take Screenshot (Raw)", "F5") == "Key for Take Screenshot (Raw): F5");
	CHECK(yavcu::KeyChangedText("Take Screenshot (Raw)", "") == "Key for Take Screenshot (Raw): None");
	CHECK(yavcu::KeyInUseText("Ctrl+D", "Capture Device") == "Ctrl+D is already used by Capture Device.");
}

TEST(status_text_several_changed_keys_are_one_message_naming_all_three)
{
	CHECK(yavcu::KeysChangedText("F11", "F12", "F10") == "Screenshot keys: Raw F11, Processed F12, Both F10");
	CHECK(yavcu::KeysChangedText("Ctrl+F5", "", "Alt+F6") == "Screenshot keys: Raw Ctrl+F5, Processed None, Both Alt+F6");
	CHECK(yavcu::KeysChangedText("", "", "") == "Screenshot keys: Raw None, Processed None, Both None");
}

TEST(status_text_adaptive_messages)
{
	CHECK(yavcu::AdaptiveMessage(0, 60.0) == "Frame generation adaptive, target 60 fps");
	CHECK(yavcu::AdaptiveMessage(0, 59.94) == "Frame generation adaptive, target 60 fps");
	CHECK(yavcu::AdaptiveMessage(72, 60.0) == "Frame generation adaptive, target 72 fps");
	CHECK(yavcu::AdaptiveMessage(0, 0.0) == "Frame generation adaptive, target the monitor's refresh rate");
	CHECK(yavcu::TargetFrameRateMessage(0, 60.0) == "Target frame rate: monitor's refresh rate (60 fps)");
	CHECK(yavcu::TargetFrameRateMessage(0, 0.0) == "Target frame rate: monitor's refresh rate");
	CHECK(yavcu::TargetFrameRateMessage(72, 144.0) == "Target frame rate: 72 fps");
	CHECK(yavcu::AdaptiveNoticeText() ==
	      "Adaptive frame generation adds delay: about one of the game's frames. It works best when the capture runs at the "
	      "console's own rate, usually 60 fps (File > Capture Source).");
}

TEST(status_text_adaptive_generator_figure)
{
	const double nan = std::numeric_limits<double>::quiet_NaN();
	CHECK(yavcu::AdaptiveGeneratorText(20.0, 60.0, 1.2, 5) == "Gen 20 to 60 fps 1.2 ms");
	CHECK(yavcu::AdaptiveGeneratorText(19.6, 59.94, 1.25, 1) == "Gen 20 to 60 fps 1.3 ms");
	CHECK(yavcu::AdaptiveGeneratorText(24.0, 60.0, 0.8, 0) == "Gen 24 to 60 fps --"); // not measured yet
	CHECK(yavcu::AdaptiveGeneratorText(8.0, 8.0, 0.0, 0) == "Gen 8 to 8 fps --");    // below 10: no frame is made
	CHECK(yavcu::AdaptiveGeneratorText(0.0, 60.0, 1.0, 3) == "Gen --");              // no real rate yet
	CHECK(yavcu::AdaptiveGeneratorText(30.0, 60.0, nan, 3) == "Gen 30 to 60 fps --");
	CHECK(yavcu::AdaptiveGeneratorText(30.0, 1e30, 1e30, 3) == "Gen 30 to 9999 fps 9999.0 ms");
}

TEST(status_text_multiplier_messages)
{
	CHECK(yavcu::MultiplierMessage(3) == "Frame generation always x3");
	CHECK(yavcu::MultiplierMessage(4) == "Frame generation always x4");
	CHECK(yavcu::TargetFrameRateUnusedMessage() == "The target frame rate is used with Adaptive; x3 and x4 follow the game's rate.");
}

TEST(status_text_multiplied_generator_figure)
{
	const double nan = std::numeric_limits<double>::quiet_NaN();
	CHECK(yavcu::MultipliedGeneratorText(20.0, 3, 60.0, false, 2.1, 5) == "Gen 20 x3 to 60 fps 2.1 ms");
	CHECK(yavcu::MultipliedGeneratorText(30.0, 3, 60.0, true, 2.1, 5) == "Gen 30 x3, held to 60 fps 2.1 ms");
	CHECK(yavcu::MultipliedGeneratorText(15.0, 4, 59.94, false, 1.25, 1) == "Gen 15 x4 to 60 fps 1.3 ms");
	CHECK(yavcu::MultipliedGeneratorText(15.0, 3, 45.0, false, 0.8, 0) == "Gen 15 x3 to 45 fps --"); // not measured yet
	CHECK(yavcu::MultipliedGeneratorText(0.0, 3, 60.0, false, 1.0, 3) == "Gen --");                   // no real rate yet
	CHECK(yavcu::MultipliedGeneratorText(30.0, 4, nan, true, nan, 3) == "Gen 30 x4, held to -- fps --");
}

TEST(status_text_driver)
{
	CHECK(yavcu::DriverFieldText(true) == "Driver: on");
	CHECK(yavcu::DriverFieldText(false) == "Driver: fullscreen needed");
	CHECK(yavcu::FrameGenModeMessage(yavcu::FrameGenMode::Driver, 0, 60.0) == "Frame generation driver");
	// Plan 19: AMD Fluid Motion Frames does not work with Direct3D 10.
	CHECK(yavcu::DriverNotOnD3D10FieldText() == "Driver: not on Direct3D 10");
	CHECK(yavcu::DriverNotOnD3D10Tip() ==
	      "AMD Fluid Motion Frames does not work with Direct3D 10. Choose Direct3D 11 or 12 in Video > Renderer to use it.");
	CHECK(std::string(yavcu::DriverNoticeTitle()) == "Driver frame generation");
	CHECK(yavcu::DriverNoticeText() ==
	      "Driver frame generation shows real frames in fullscreen with VSync off, so that AMD Fluid Motion Frames can add frames. "
	      "Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin Edition. The program cannot tell "
	      "whether the driver is adding frames.\n\nThis message is shown once.");
}

TEST(status_text_frame_gen_mode_message)
{
	using yavcu::FrameGenMode;
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Off, 0, 60), std::string("Frame generation off"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Auto, 0, 60), std::string("Frame generation automatic"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Always, 0, 60), std::string("Frame generation always x2"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::X3, 0, 60), yavcu::MultiplierMessage(3));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::X4, 0, 60), yavcu::MultiplierMessage(4));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Adaptive, 90, 60), yavcu::AdaptiveMessage(90, 60));
}
