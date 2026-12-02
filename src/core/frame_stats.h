// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "core/adaptive.h"
#include "core/scaling.h"

namespace yavcu {

struct StatsSnapshot {
	// (n - 1) / span over the n presents of the last second, span from the oldest to the newest of
	// them; 0 with fewer than three, and 0 when the newest is older than twice their mean interval
	// or 250 ms, whichever is larger.
	double fps = 0.0;
	double jitter_ms = 0.0; // standard deviation of the present intervals
	double delay_ms = 0.0;  // mean time from engine pickup to present
	uint64_t presented = 0;
	uint64_t dropped = 0;
	uint64_t limited = 0; // frames held back by the frame rate limit (plan 12): neither presented nor dropped
	uint64_t generated = 0;        // in-between frames presented (frame generation)
	double added_delay_ms = 0.0;   // mean wait of a real frame behind its in-between frame; 0 without one
	double generate_ms = 0.0;      // mean time the generator took per source frame
	uint64_t last_present_ns = 0;
	// When a source frame last reached the output: a real present (Off, x2), or a captured picture taken into Adaptive's
	// timeline (its arrival). Adaptive presents at every refresh with or without new frames, so its presents say nothing about
	// the capture (OutputFlow::presentedRecently reads this). 0: none yet.
	uint64_t last_frame_ns = 0;
	// Display times: when presents reached the screen (see FrameStats::onDisplayed), over everything
	// reported since the last restartDisplay(), not a rolling window. All 0 while nobody reports them
	// (OutputStage::setDisplayTiming).
	double display_interval_ms = 0.0; // mean time on screen between one present and the next
	double display_jitter_ms = 0.0;   // standard deviation of those intervals
	double display_delay_ms = 0.0;    // mean time from engine pickup to the screen, real frames only
	uint64_t displayed = 0;           // presents whose display time was reported
	uint64_t display_missed = 0;      // presents in between whose display time was never seen
	uint64_t pace_timeouts = 0;       // waits before a present that ran into their time limit (the swap chain was not ready)
	uint64_t generation_skips_wasted = 0; // skips that did not hold (PaceCatchUp::wastedSkips)
	uint64_t generation_skips_repeated = 0; // of them, skips that held by the look and not over the longer look's window of 2.5 times the interval between skips (PaceCatchUp::repeatedSkips)
	uint64_t catch_up_limit_ns = 0;       // the catch-up's small-lag limit now (0 until the output thread runs)
	uint64_t generation_skips_display = 0;        // of generation_skips, those made by the display rule
	uint64_t generation_skips_display_wasted = 0; // display-rule skips that did not hold
	uint64_t catch_up_display_limit_ns = 0;       // the display rule's limit for the time from a real present's end to the screen now (0: no refresh period known)
	uint64_t generation_skips = 0;    // in-between frames left out by any rule of the catch-up (the lag rules and the display rule; a running count; not dropped frames)
	uint64_t catch_up_display_off_since_ns = 0; // NowNs() when the display rule was last switched off (a skip did not hold), 0 if never; it stays off for PaceCatchUp::kDisplayOffNs
	// Scaling (core/scaling.h): the filter the last present drew with and whether it was Lanczos standing in for a
	// filter that only enlarges; the mean graphics-card time of that filter's draws per present over its last 64
	// measured presents (0 and scaling_timed 0 before the first measurement of that filter); the filters that could
	// not be built since the output stage was made (ScalingBit of each).
	ScalingFilter scaling_filter = ScalingFilter::Bilinear;
	bool scaling_fell_back = false;
	double scaling_ms = 0.0;
	uint64_t scaling_timed = 0;
	uint32_t scaling_failed = 0;
	// Repeat detection (plan 8, core/adaptive.h), while it is asked for or Adaptive runs: the pictures compared since the
	// counts last started, and each picture's largest block figure in the bins of RepeatBin, apart for repeats and new frames
	// (IsRepeat with the threshold in use).
	uint64_t repeat_compared = 0;
	std::array<uint64_t, kRepeatBins> repeat_bins{};
	std::array<uint64_t, kRepeatBins> new_bins{};
	// Adaptive frame generation (plan 8): whether it ran since restartAdaptive(); the game's new frames per second and D as
	// the output thread last passed them; whether frames are made now; the frame times at which a hitch was shown; the
	// pictures set aside as repeats and the new frames since restartAdaptive(); the presents of a new picture per second (the
	// rate shown, measured as fps is); the mean D over the presents since the display figures last started (restartDisplay)
	// or restartAdaptive().
	bool adaptive = false;
	double adaptive_real_fps = 0.0;
	double adaptive_shown_fps = 0.0;
	double adaptive_delay_ms = 0.0;
	double adaptive_delay_mean_ms = 0.0;
	bool adaptive_generating = false;
	uint64_t adaptive_hitches = 0;
	uint64_t adaptive_repeats = 0;
	uint64_t adaptive_new_frames = 0;
	// x3 and x4 (plan 9): the rate frames are made for and whether it is held to the monitor's rate (MultipliedTarget), as
	// the output thread last passed them; with Adaptive the target in use and false. 0 and false after restartAdaptive().
	double adaptive_target_fps = 0.0;
	bool adaptive_held = false;
	// The program's own generator's graphics-card time per made frame: the mean of the last 64 measured (0 before the first),
	// while OutputStage::setGeneratorTiming is on.
	double generator_ms = 0.0;
	uint64_t generator_timed = 0;
	// Of those, the frames that computed their pair's motion fields (the first frame of each new pair; the others are made from
	// fields already made and cost far less): the median and the largest of the last 64 such times measured (0 before the
	// first), and how many were measured.
	double generator_new_pair_median_ms = 0.0;
	double generator_new_pair_max_ms = 0.0;
	uint64_t generator_new_pair_timed = 0;
};

// Rolling statistics over the most recent presented frames. Not thread-safe;
// the owner guards it.
class FrameStats {
public:
	// How many of the last values each rolling mean, median and largest covers (the generator's times, the delays).
	static constexpr std::size_t kSamples = 64;

	void onPresent(uint64_t pickup_ns, uint64_t present_ns);
	// An in-between frame of frame generation was presented: it counts in the present intervals (fps and
	// jitter), not in `presented` or the delay mean. generate_ms is the generator's time for its source frame.
	void onGeneratedPresent(uint64_t present_ns, double generate_ms);
	void onDropped(uint64_t count);
	void onLimited(uint64_t count); // frames the frame rate limit held back
	void onPaceTimeout(); // a wait before a present ran into its time limit; a running count, never reset
	// The in-between frame of a source frame was left out to catch up (see PaceCatchUp); a running count, never
	// reset. The real frame is presented, so this is not a dropped frame.
	void onGenerationSkip(bool by_display_rule = false); // by_display_rule: also counted in generation_skips_display
	// The catch-up's own figures, as the output thread last saw them: skips that did not hold (a running
	// count) and the small-lag limit now. Not changed by restartDisplay().
	void setCatchUp(uint64_t wasted_skips, uint64_t limit_ns);
	void setCatchUpRepeated(uint64_t repeated); // PaceCatchUp::repeatedSkips; not changed by restartDisplay()
	// The same for the display rule: skips that did not hold (running count) and its limit now.
	void setDisplayCatchUp(uint64_t wasted_skips, uint64_t limit_ns, uint64_t off_since_ns);
	// A present reached the screen. present_count is the swap chain's running count of that present,
	// display_ns the time of the vertical blank it was shown at, pickup_ns the engine pickup time of a real
	// frame (0 for an in-between frame or a redraw). An interval counts only between two presents whose
	// counts follow each other; a gap in the counts adds to display_missed instead, and a count that goes
	// back (a new swap chain) starts again. The same count twice is ignored.
	void onDisplayed(uint32_t present_count, uint64_t display_ns, uint64_t pickup_ns);
	void restartDisplay(); // forgets every display time: the display figures start again
	// The next reported present has no predecessor (a new swap chain counts from the start again): no
	// interval and no miss is counted up to it. The figures gathered so far stay.
	void forgetLastDisplayed();
	// Scaling: the filter the last present drew with (and whether it was a fallback); the graphics card's time of
	// one present's scaling draws, measured for `filter` (a time of another filter than the last one starts the mean
	// again); a filter that could not be built (a running mask, never reset).
	void onScalingUsed(ScalingFilter used, bool fell_back);
	void onScalingTime(ScalingFilter filter, double gpu_ms);
	void restartScalingTime(); // forgets the measured times (the scaling timing was switched on or off)
	void onScalingFailed(ScalingFilter filter);
	// Repeat detection: one captured picture's block-difference figures (nothing is counted when nothing was compared), and
	// the counts started again (OutputStage::setRepeatFigures).
	void onRepeatFigures(const BlockDiffFigures &figures);
	void restartRepeatFigures();
	// Adaptive (plan 8). A captured picture taken into the timeline: counted in `presented` (the frame-count rules count it
	// as a frame that reached the output) and as a repeat or a new frame.
	void onAdaptivePicture(bool repeat, uint64_t arrival_ns = 0); // arrival_ns: last_frame_ns (0 leaves it)
	// A present of Adaptive at present_ns, for the moment picked up at pickup_ns (AdaptiveTimeline::pickupOf): counted in the
	// present window (fps, jitter, the delay mean), in `generated` when the generator made its picture, in the rate shown when
	// its picture differs from the previous present's; delay_ns is D at that present.
	void onAdaptivePresent(uint64_t present_ns, uint64_t pickup_ns, bool made, bool new_picture, uint64_t delay_ns);
	// One made frame's graphics-card time; new_pair: that frame computed its pair's motion fields.
	void onGeneratorTime(double gpu_ms, bool new_pair = false);
	void restartGeneratorTime();         // the generator timing was switched: the measured times start again
	// The timeline's figures as the output thread last saw them.
	void setAdaptiveFigures(double real_fps, uint64_t delay_ns, bool generating, uint64_t hitches);
	void setAdaptiveTarget(double target_fps, bool held);
	void restartAdaptive(); // Adaptive (re)started: its figures start again (`presented` and `generated` are running counts)
	StatsSnapshot snapshot(uint64_t now_ns) const;

private:
	// The mean, the median (the upper of the two middle values for an even count) and the largest of the last kSamples values;
	// 0 without one.
	class Samples {
	public:
		void add(double value);
		double mean() const;
		double median() const;
		double largest() const;

	private:
		static constexpr std::size_t kSamples = FrameStats::kSamples;
		std::array<double, kSamples> values_{};
		std::size_t next_ = 0;
		std::size_t count_ = 0;
	};
	void push(uint64_t present_ns, uint64_t delay_ns, bool real);

	static constexpr std::size_t kWindow = 256;
	static constexpr uint64_t kGroupGapNs = 100'000'000ull; // a real frame this soon after its in-between frame
	std::array<uint64_t, kWindow> present_{};
	std::array<uint64_t, kWindow> delay_{};
	std::array<bool, kWindow> real_{};
	std::size_t count_ = 0;
	std::size_t next_ = 0;
	uint64_t presented_ = 0;
	uint64_t last_frame_ns_ = 0;
	uint64_t dropped_ = 0;
	uint64_t limited_ = 0;
	uint64_t generated_ = 0;
	uint64_t pace_timeouts_ = 0;
	uint64_t generation_skips_ = 0;
	uint64_t generation_skips_display_ = 0;
	uint64_t generation_skips_display_wasted_ = 0;
	uint64_t catch_up_display_limit_ns_ = 0;
	uint64_t catch_up_display_off_since_ns_ = 0;
	uint64_t generation_skips_wasted_ = 0;
	uint64_t generation_skips_repeated_ = 0;
	uint64_t catch_up_limit_ns_ = 0;
	uint64_t last_generated_ns_ = 0; // 0: none waiting for its real frame
	// Display times since the last restartDisplay(): running sums, in milliseconds.
	struct Display {
		bool have_last = false;
		uint32_t last_count = 0;
		uint64_t last_ns = 0;
		uint64_t displayed = 0;
		uint64_t missed = 0;
		uint64_t intervals = 0;
		double interval_sum = 0.0;
		double interval_sq = 0.0;
		uint64_t delays = 0;
		double delay_sum = 0.0;
	};
	Display display_;
	Samples added_;
	Samples generate_;
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	ScalingFilter scaling_timed_filter_ = ScalingFilter::Bilinear;
	uint64_t scaling_timed_ = 0;
	Samples scaling_ms_;
	uint32_t scaling_failed_ = 0;
	uint64_t repeat_compared_ = 0;
	std::array<uint64_t, kRepeatBins> repeat_bins_{};
	std::array<uint64_t, kRepeatBins> new_bins_{};
	bool adaptive_ = false;
	double adaptive_real_fps_ = 0.0;
	uint64_t adaptive_delay_ns_ = 0;
	bool adaptive_generating_ = false;
	uint64_t adaptive_hitches_ = 0;
	double adaptive_target_fps_ = 0.0;
	bool adaptive_held_ = false;
	uint64_t adaptive_repeats_ = 0;
	uint64_t adaptive_new_ = 0;
	double adaptive_delay_sum_ms_ = 0.0; // since restartDisplay() or restartAdaptive()
	uint64_t adaptive_delay_count_ = 0;
	std::array<uint64_t, kWindow> shown_{}; // the times of the presents of a new picture
	std::size_t shown_count_ = 0;
	std::size_t shown_next_ = 0;
	Samples generator_;
	uint64_t generator_timed_ = 0;
	Samples generator_new_pair_; // the frames that computed their pair's motion fields
	uint64_t generator_new_pair_timed_ = 0;
};

} // namespace yavcu
