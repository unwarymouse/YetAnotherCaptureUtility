// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace yavcu {

// Adaptive frame generation (plan 8): the decisions that need no graphics card. The output thread feeds the timeline
// every captured picture and the game's new frames, and asks it at every frame time what to show.

// ---- Repeats -------------------------------------------------------------------------------------------------------

// The block-difference figures of one captured picture against the picture before it (output/repeat_detector.h): the
// picture is cut into blocks of 8 by 8 pixels, and a block's figure is the sum of the absolute differences of its
// pixels' brightness (0 to 255 each), so 0 to 16320 for a whole block.
struct BlockDiffFigures {
	uint32_t blocks = 0;  // blocks compared; 0: nothing was compared (the first picture, or a new size)
	uint32_t largest = 0; // the largest block figure
	uint32_t changed = 0; // blocks whose figure is above the detector's threshold (information for the checks)
	bool operator==(const BlockDiffFigures &) const = default;
};

constexpr uint32_t kBlockPixels = 64;
// The starting threshold, to be set from the capture card's noise on the owner's console (the live check prints the
// distribution): a block has changed when the mean brightness difference of its pixels is above this many levels of 255.
constexpr double kRepeatThresholdLevels = 2.0;
// The threshold as a block figure: levels times 64, rounded down; 0 for levels at or below 0 (or not a number).
uint32_t BlockThreshold(double threshold_levels);
// A repeat: something was compared and no block changed by more than the threshold. A picture with nothing to compare
// with (blocks 0) is a new frame.
bool IsRepeat(const BlockDiffFigures &figures, double threshold_levels = kRepeatThresholdLevels);

// The live check's distribution of each picture's largest block figure, in bins of the mean difference per pixel
// (levels of 255): 0, at most 0.25, 0.5, 1, 2, 4, 8, 16, 32, and above 32.
constexpr int kRepeatBins = 10;
int RepeatBin(uint32_t largest);
const char *RepeatBinName(int bin); // "0", "<=0.25", "<=0.5", "<=1", "<=2", "<=4", "<=8", "<=16", "<=32", ">32" (clamped)

// ---- The target ----------------------------------------------------------------------------------------------------

constexpr int kTargetFpsMin = 30;
constexpr int kTargetFpsMax = 240;
// [framegen] target_fps: 0 (the monitor's refresh rate) or kTargetFpsMin to kTargetFpsMax.
bool ValidTargetFps(int target_fps);
// The rate frames are made for: the target (the monitor's rate for 0, and for a value that is not valid), held to the
// monitor's rate. A custom target with no known monitor rate is used as it is; 0 when nothing is known.
double EffectiveTargetFps(int target_fps, double monitor_hz);

// ---- Fixed multipliers (plan 9) ------------------------------------------------------------------------------------

// x3 and x4 run on Adaptive's machinery with one difference: the target is `multiplier` times the game's real rate, held to
// the monitor's rate (nothing the screen cannot show is made: the owner's choice of 2026-11-16). The game's rate is used as
// a whole number that changes only when the real rate is kMultiplierStepFps or more away from it: TargetFrameTimes starts a
// new grid at every changed rate, and the real rate jitters by a fraction of a frame (20.0, 19.9, 20.1 for a 20 fps game).
// While that whole number is below kMinGeneratingFps (no frame is made then; also before the real rate is known), and for a
// multiplier other than 3 or 4, the target is the monitor's rate, as Adaptive's default target, so that rule stays as it is.
constexpr double kMultiplierStepFps = 0.75;

struct MultipliedRate {
	double fps = 0.0;  // the rate frames are made for (what TargetFrameTimes is given); 0 when nothing is known
	bool held = false; // multiplier times the game's rate is above the monitor's rate by more than 0.5 %: held to it
};

class MultipliedTarget {
public:
	void reset();
	// At every frame time of x3 or x4: the game's real rate (AdaptiveTimeline::realFps), the multiplier and the monitor's
	// (panel's) rate, 0 when not known. A monitor rate that is not known leaves the product as it is.
	MultipliedRate onRealFps(double real_fps, int multiplier, double monitor_hz);
	double gameFps() const { return game_fps_; } // the whole-number rate in use; 0 before the first

private:
	double game_fps_ = 0.0;
};

// The time of the refresh a present is for (the time TargetFrameTimes::onRefresh is given), from the time the output thread
// woke for it. The swap chain signals at a refresh, but the thread can take the signal late (an acquire() that waited for the
// graphics card was measured just before a refresh, 2026-11-16), and the compositor can signal a refresh late or skip one;
// with the wake time itself the moment shown, and with it the motion, jumps by as much. So the refresh times stay on the
// grid of the last one: a wake k >= 1 whole periods after the last refresh time plus a remainder is the refresh k periods
// on, plus at most kRefreshSlewNs of the remainder (enough to follow a true period a little longer than the one known); a
// wake up to kRefreshEarlyNs before the k-th refresh on the grid (k >= 2: the wakes jitter around the refreshes, and the grid
// can lie a little after them) is that refresh (the wake was not late), so the interval stays a whole number of refreshes; a
// wake less than one period after the last refresh time is the refresh time itself (the grid moves to it). A wake k >= 2
// periods on with a remainder above kRefreshReanchorNs (the self-test's lateness limit) is a refresh time of its own too: the
// grid was stale (a gap in the presents, or a period that changed), while a refresh the compositor signalled late lands near
// a grid point. Without a known period or a last refresh time (0), the wake time. The output stage records wake minus refresh
// time per present, at least 0 (a stall stays visible).
constexpr uint64_t kRefreshSlewNs = 250'000;
constexpr uint64_t kRefreshEarlyNs = 1'000'000;
constexpr uint64_t kRefreshReanchorNs = 4'000'000;
uint64_t RefreshTime(uint64_t wake_ns, uint64_t last_refresh_ns, uint64_t period_ns);

// The period Adaptive's refresh grid and the catch-up's display rule count in: the desktop's composition period (the clock of the
// presents and of DXGI's frame statistics), the panel's when that is not known, 0 when neither is. A 42 Hz panel composed at
// 60 Hz gives the composition's.
uint64_t GridPeriodNs(uint64_t composition_period_ns, uint64_t panel_period_ns);

// The output thread reads the display's periods at most once a second; two late wakes in a row ask for the next read at once,
// but never sooner than kMinRefreshReReadNs after the last read (lateness that lasts must not bypass the limit at every second
// present). EarlierRefreshRead gives the time of the next read after such a request: next_read_ns brought forward to the floor,
// or left as it is when it is due earlier (0: asked for already).
constexpr uint64_t kMinRefreshReReadNs = 250'000'000;
uint64_t EarlierRefreshRead(uint64_t next_read_ns, uint64_t last_read_ns);

// The frame times of a target. The output thread calls onRefresh once per monitor refresh (when the swap chain can take a
// frame) with the time it woke for it. With a target at the monitor's rate (within 0.5 %), or no known rate, every
// refresh is a frame time of its own: the wake time. Below it the frame times lie on a grid of 1 / effective_fps seconds
// that starts half a refresh before the first wake (so that a wake a little early or late, up to a quarter of a refresh,
// still sees the same frame time), and each refresh shows the newest frame time at or before its wake: a target that
// does not divide the monitor's rate shows unevenly, as in Lossless Scaling. A changed rate starts a new grid.
class TargetFrameTimes {
public:
	void reset();
	// The frame time to show at this refresh; *new_frame says whether it differs from the one of the last call.
	uint64_t onRefresh(uint64_t wake_ns, double effective_fps, double monitor_hz, bool *new_frame);

private:
	double grid_fps_ = 0.0; // the rate of the grid in use; 0: every refresh is a frame time
	uint64_t anchor_ns_ = 0;
	bool have_last_ = false;
	uint64_t last_ns_ = 0;
};

// ---- Rules ---------------------------------------------------------------------------------------------------------

constexpr double kMinGeneratingFps = 10.0;
// Frames are made only while the game shows at least 10 new frames a second (a still picture has none).
bool GeneratesFrames(double real_fps);
// The sound's delay with Adaptive, in ms: D plus half a monitor refresh (a frame time is the refresh at which its present
// is made, and Off shows a frame half a refresh after its arrival on average), rounded, at most 1000. D below 0 or not a
// number counts as 0; without a known monitor rate D alone. A starting value: the controller's live measurement replaces it.
int AdaptiveAudioDelayMs(double delay_ms, double monitor_hz);

// ---- The checks' bar positions -------------------------------------------------------------------------------------

// The green level half-way between the test pattern's background (128) and its white bar (255).
constexpr double kBarLevel = 191.5;
// In a row of 4-byte pixels (B, G, R, A or R, G, B, A: green is channel 1 in both), the first place from the left where
// `channel` rises through `level`, between two neighbouring pixels, to a part of a pixel. Pixel k's centre is at k + 0.5,
// so a hard step from pixel k - 1 (low) to pixel k (high) with the level half-way gives exactly k: the bar's first pixel.
// -1 when it never rises through it.
double RisingEdge(const uint8_t *row, uint32_t width, int channel, double level);
// The same for the first fall through `level` after `from` (a position as RisingEdge returns it; below 0: from the start):
// a hard step from pixel k - 1 (high) to pixel k (low) gives k, the first pixel after the bar. -1 when there is none.
double FallingEdge(const uint8_t *row, uint32_t width, int channel, double level, double from);

// ---- The timeline --------------------------------------------------------------------------------------------------

// New frames kept (the presenter keeps as many textures): 16, so that the pair of a moment D late is still kept for a game
// at up to about 100 new frames a second with D at its 150 ms (8 were too few above about 53).
constexpr std::size_t kAdaptiveHistory = 16;
constexpr int64_t kAdaptiveWindowNs = 2'000'000'000;  // "recent": the waits D's percentile is taken of, and the clocks' offset
constexpr int64_t kRateWindowNs = 1'000'000'000;      // the real rate: the new frames of the last second
constexpr int64_t kMaxDelayNs = 150'000'000;          // D at most; a longer wait is a stall, not a frame rate (left out)
constexpr int64_t kShrinkNsPerSecond = 10'000'000;    // D shrinks by at most 10 ms a second
constexpr int64_t kSnapNs = 1'000'000;                // a moment within 1 ms of a real frame shows that frame
constexpr int64_t kOffsetSlewNsPerSecond = 2'000'000; // after the first 2 seconds the clocks' offset moves at most 2 ms a second
constexpr int64_t kGeneratorAllowanceNs = 4'000'000;  // the generator's time in D: the bench's limit at 1080p (Task 4)
constexpr int64_t kClockBackNs = 1'000'000;           // a capture time more than this before the newest: the source's clock broke

enum class AdaptiveKind {
	Nothing, // no new frame yet: the newest captured picture as it is
	Real,    // the kept frame `a` as it is
	Between, // the frame at t between the kept frames a and b
};

// What to show at one frame time.
struct AdaptiveShow {
	AdaptiveKind kind = AdaptiveKind::Nothing;
	uint64_t a = 0;            // the id of the real frame (Real), or of the earlier frame of the pair (Between)
	uint64_t b = 0;            // the later frame of the pair (Between); a for Real
	double t = 0.0;            // Between: 0 < t < 1; 0 otherwise
	uint64_t moment_ns = 0;    // the moment shown, on the source's clock: a real frame's capture time, or the moment between
	uint64_t a_capture_ns = 0; // the capture times of a and b (both a's for Real)
	uint64_t b_capture_ns = 0;
	bool hitch = false;        // frames are made and the moment passed the newest real frame: that frame is shown (again)
	bool generating = false;   // frames are made now (GeneratesFrames of the real rate)
};

// The game's timeline, shown late by D. The capture times come from the source's own clock; the moment shown for a frame
// time (the NowNs() clock) is "frame time minus D", mapped onto the source's clock by the smallest arrival-minus-capture
// time of the last 2 seconds. D is a typical recent wait (the wait within which 9 in 10 of the new frames of the last 2
// seconds arrived; a wait is how long after the moment of a new frame the next new frame arrived: their gap plus its
// lateness; the owner's choice of 2026-11-16, it was the longest wait) plus an allowance for the generator; it grows at
// once and shrinks slowly. The moment never goes back (after D grew the last picture is shown again) and never past the
// newest real frame: while a wait is longer than D the newest picture is held (a hitch) and the timeline goes on from
// where the moment is when the late frame arrives.
// Below 10 new frames a second only real frames are shown. Not thread-safe: the output thread owns it.
class AdaptiveTimeline {
public:
	void reset();
	// Every captured picture, repeats included, as the output thread has it: its capture time (the source's clock), the
	// engine's pickup time and the arrival time (NowNs(), after its repeat check). True when the source's clock broke (a
	// capture time more than kClockBackNs before the newest picture's, as when a capture source is opened again at the same
	// size and its stream time starts again near 0; or arrival minus capture more than kAdaptiveWindowNs from offsetNs()):
	// the timeline then started again (reset()) with this picture, and the caller forgets what it kept of the old one.
	bool onPicture(uint64_t capture_ns, uint64_t pickup_ns, uint64_t arrival_ns);
	// A picture that is a new frame of the game (after onPicture for it), kept under `id`; the newest kAdaptiveHistory are kept.
	void onNewFrame(uint64_t id, uint64_t capture_ns, uint64_t arrival_ns);
	// What to show at frame_ns (TargetFrameTimes). Updates D first. want_real: a screenshot waits, so the next real frame
	// is shown instead of a frame between (forward, never back).
	AdaptiveShow decide(uint64_t frame_ns, uint64_t allowance_ns, bool want_real = false);
	int64_t delayNs() const { return delay_ns_; }
	// The new frames whose capture time is within the last second of the newest picture's, as intervals per second between
	// the first and the last of them (the wait since the last counts once it is longer than their mean interval); with fewer
	// than two, their count.
	double realFps() const;
	bool generating() const { return GeneratesFrames(realFps()); }
	uint64_t hitches() const { return hitches_; } // frame times at which a hitch was shown, since reset()
	// The NowNs() time a picture of capture time capture_ns would have been picked up at (the smallest pickup-minus-capture
	// time of the last 2 seconds added): a present's pickup time for the delay figures. capture_ns before any picture.
	uint64_t pickupOf(uint64_t capture_ns) const;
	std::size_t kept() const { return kept_count_; }
	int64_t offsetNs() const { return offset_; } // arrival minus capture as used; for the checks

private:
	struct Kept {
		uint64_t id = 0;
		int64_t capture = 0;
	};
	struct Picture {
		int64_t arrival = 0;
		int64_t arrival_offset = 0; // arrival minus capture
		int64_t pickup_offset = 0;  // pickup minus capture
	};
	struct Wait {
		int64_t arrival = 0;
		int64_t wait = 0;
	};
	// Each ring holds everything of its 2 second window at the highest rate the program accepts (240 a second: 480 entries);
	// the windows themselves are pruned by time.
	static constexpr std::size_t kPictureRing = 512;
	static constexpr std::size_t kWaitRing = 512;
	static constexpr std::size_t kRateRing = 512;
	const Kept &keptAt(std::size_t i) const { return kept_[(kept_first_ + i) % kAdaptiveHistory]; } // 0: the oldest

	std::array<Kept, kAdaptiveHistory> kept_{};
	std::size_t kept_first_ = 0;
	std::size_t kept_count_ = 0;
	std::array<Picture, kPictureRing> pictures_{};
	std::size_t pictures_next_ = 0;
	std::size_t pictures_count_ = 0;
	std::array<Wait, kWaitRing> waits_{};
	std::size_t waits_next_ = 0;
	std::size_t waits_count_ = 0;
	std::array<int64_t, kRateRing> new_captures_{};
	std::size_t new_next_ = 0;
	std::size_t new_count_ = 0;
	bool have_offset_ = false;
	int64_t offset_ = 0;
	int64_t pickup_offset_ = 0;
	int64_t offset_time_ = 0;   // the arrival of the last update of the offsets
	int64_t first_arrival_ = 0; // the first picture's arrival since reset()
	bool have_newest_ = false;
	int64_t newest_capture_ = 0; // the newest picture's capture time: the source's "now"
	bool have_decided_ = false;
	int64_t delay_ns_ = 0;
	int64_t last_decide_ns_ = 0;
	bool have_moment_ = false;
	int64_t last_moment_ = 0; // where the next moment starts at least
	int64_t last_shown_ = 0;  // the moment the last decision showed
	uint64_t hitches_ = 0;
};

} // namespace yavcu
