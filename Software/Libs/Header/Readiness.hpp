/**
 ******************************************************************************
 * @file    Readiness.hpp
 * @brief   Turns one PVT-B result into a call: compared with *your* normal,
 *          not with a population cut-off.
 *
 * Reaction speed differs a lot between people, so a fixed millisecond line
 * would call a naturally slow person "fatigued" every day. Sleep research
 * reads the PVT against the same person's own rested level instead; this
 * module does the same. The first kCalibration tests learn the normal
 * (median of the last kBaselineN medians); after that every test is scored
 * as a percentage against it. Lapses still count on their own: a session
 * with one lapse in five is a bad sign whatever the median says.
 *
 * The history is also the saved-file and inter-process layout (NRR2). It is
 * packed and fixed-width; every field survives a reboot and a message queue.
 *
 * Pure logic, no kernel: the history is passed in.
 ******************************************************************************
 */

#ifndef NR_READINESS_HPP
#define NR_READINESS_HPP

#include <cstdint>

namespace Rd
{

constexpr uint32_t kMaxHistory  = 14;   ///< tests kept (two weeks of daily checks)
constexpr uint32_t kBaselineN   = 7;    ///< most recent tests that define "normal"
constexpr uint32_t kCalibration = 3;    ///< tests needed before a personal call

// Thresholds against the personal normal. Day-to-day noise of a rested
// person's PVT median is a few percent; 10 % slower is a clear dip.
constexpr int32_t  kDrainedSlowerPct = 10;   ///< default; user setting is 4..15
constexpr int32_t  kPrimedFasterPct  = 4;
constexpr uint32_t kDrainedLapsePct  = 20;
constexpr uint32_t kPrimedLapsePct   = 5;

constexpr uint8_t  kDrainedMinPct     = 4;
constexpr uint8_t  kDrainedMaxPct     = 15;
constexpr uint8_t  kDefaultDrainedPct = 10;

/// Sentinels for fields a migrated NRR1 entry never had.
constexpr int8_t  kDeltaUnknown = static_cast<int8_t>(-128);   ///< INT8_MIN
constexpr uint8_t kCountUnknown = 0xFF;

enum class State : uint8_t { NONE = 0, LEARNING, PRIMED, NORMAL, DRAINED };

#pragma pack(push, 1)

/// One finished test. Exactly 8 bytes; see the static_assert below.
struct Entry
{
    uint16_t medianMs    = 0;
    int8_t   deltaPct    = kDeltaUnknown;   ///< + slower, - faster; unknown if fixed
    uint8_t  lapsePct    = 0;
    uint8_t  trials      = kCountUnknown;   ///< 0xFF = unknown (NRR1 entry)
    uint8_t  lapses      = kCountUnknown;   ///< 0xFF = unknown (NRR1 entry)
    uint8_t  falseStarts = kCountUnknown;   ///< 0xFF = unknown (NRR1 entry)
    uint8_t  state       = 0;
};

/// Header + entries; also the IPC payload and the flash body.
struct History
{
    char    magic[4] = { 'N', 'R', 'R', '2' };
    uint8_t count = 0;
    uint8_t drainedSlowerPct = kDefaultDrainedPct;
    uint8_t baselineStartIdx = 0;   ///< first test that may define "normal"
    uint8_t flags = 0;
    Entry   e[kMaxHistory] = {};

    /// Append, dropping the oldest when full. The baseline window follows.
    void push(const Entry& x);

    /// i = 0 is the oldest kept.
    const Entry& at(uint32_t i) const { return e[i]; }

    /// Tests since the last baseline reset (0..kMaxHistory).
    uint32_t activeCount() const
    {
        return baselineStartIdx < count ? count - baselineStartIdx : 0;
    }
};

#pragma pack(pop)

static_assert(sizeof(Entry) == 8, "Entry must stay 8 bytes: flash and IPC layout");
static_assert(sizeof(History) == 8 + kMaxHistory * sizeof(Entry),
              "History must stay 120 bytes: flash and IPC layout");

struct Reading
{
    State    state      = State::NONE;
    uint32_t baselineMs = 0;      ///< 0 while learning
    int32_t  deltaPct   = 0;      ///< + slower, - faster than normal
    uint32_t lapsePct   = 0;
    uint32_t testNo     = 0;      ///< 1-based count including this test (for LEARNING)
    uint8_t  score      = 0;      ///< 0..100 for the gauge
};

/// Median of the last kBaselineN medians in the active slice, 0 if fewer than
/// kCalibration. DRAINED tests are left out so a tired block cannot drag the
/// normal down; if fewer than kCalibration rested tests remain, all are used.
uint32_t baselineMs(const History& h);

/// True when every bounded field is sane.
bool validEntry(const Entry& e);
bool validHistory(const History& h);

/// All-default history (empty, 10 %, no reset).
void defaultHistory(History& h);

/// Judge a finished test against the history *before* it.
/// @p trials < @p minTrials gives NONE (too short to judge, not saved).
Reading assess(const History& before, uint32_t medianMs, uint32_t lapses, uint32_t trials,
               uint32_t minTrials);

} // namespace Rd

#endif
