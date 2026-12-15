#include <gtest/gtest.h>

#include <cstring>

#include "HistoryFile.hpp"
#include "Presenter.hpp"
#include "Readiness.hpp"

using namespace Rd;
using namespace Nr;

namespace
{
bool eq(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

Entry entry(uint16_t ms, int8_t delta, uint8_t lapsePct, uint8_t trials, uint8_t lapses,
            uint8_t early, uint8_t state)
{
    Entry e;
    e.medianMs    = ms;
    e.deltaPct    = delta;
    e.lapsePct    = lapsePct;
    e.trials      = trials;
    e.lapses      = lapses;
    e.falseStarts = early;
    e.state       = state;
    return e;
}

History withN(int n, uint16_t ms, uint8_t state)
{
    History h;
    for (int i = 0; i < n; ++i) {
        h.push(entry(ms, 0, 0, 30, 0, 0, state));
    }
    return h;
}

void put16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void put32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

struct Session
{
    Presenter p;
    uint32_t  now = 0;
    void finish(uint32_t reactionMs)
    {
        p.press(Button::R1, now);
        for (uint32_t g = 0; g < 200000 && p.frame(now).layout != Layout::RESULT; ++g) {
            now += 10;
            p.tick(now);
            if (eq(p.frame(now).title, "GO")) {
                now += reactionMs;
                p.press(Button::R1, now);
            }
        }
    }
};
} // namespace

// ---- NRR1 -> NRR2 -----------------------------------------------------------

TEST(HistoryFile, MigratesNRR1WithUnknownSentinels)
{
    uint8_t v1[kFileV1Bytes] = {};
    std::memcpy(v1, "NRR1", 4);
    put32(v1 + 4, 2);
    put16(v1 + 8, 300);   v1[10] = 0;  v1[11] = static_cast<uint8_t>(State::NORMAL);
    put16(v1 + 12, 320);  v1[14] = 10; v1[15] = static_cast<uint8_t>(State::DRAINED);

    History h;
    ASSERT_TRUE(decodeFile(v1, sizeof v1, h));
    EXPECT_EQ(h.count, 2u);
    EXPECT_EQ(h.drainedSlowerPct, 10u);
    EXPECT_EQ(h.baselineStartIdx, 0u);
    EXPECT_EQ(h.e[0].medianMs, 300u);
    EXPECT_EQ(h.e[0].state, static_cast<uint8_t>(State::NORMAL));
    EXPECT_EQ(h.e[0].deltaPct, kDeltaUnknown);
    EXPECT_EQ(h.e[0].trials, kCountUnknown);
    EXPECT_EQ(h.e[0].lapses, kCountUnknown);
    EXPECT_EQ(h.e[0].falseStarts, kCountUnknown);
}

TEST(HistoryFile, RejectsTruncatedCorruptAndOutOfRange)
{
    History h = withN(3, 300, static_cast<uint8_t>(State::NORMAL));
    h.drainedSlowerPct = 5;
    h.baselineStartIdx = 1;
    uint8_t buf[kFileBytes] = {};
    ASSERT_TRUE(encodeFile(h, buf));

    History out;
    EXPECT_FALSE(decodeFile(buf, kFileBytes - 1, out));
    EXPECT_EQ(out.count, 0u);

    buf[kFileBytes - 1] ^= 0xFF;                 // checksum
    EXPECT_FALSE(decodeFile(buf, kFileBytes, out));
    EXPECT_EQ(out.count, 0u);

    uint8_t bad[kFileV1Bytes] = {};
    std::memcpy(bad, "NRR1", 4);
    put32(bad + 4, 15);                          // more than 14
    EXPECT_FALSE(decodeFile(bad, sizeof bad, out));
}

TEST(HistoryFile, RoundTripKeepsEveryFieldAndSettings)
{
    History h;
    h.drainedSlowerPct = 5;
    h.baselineStartIdx = 2;
    h.push(entry(349, 16, 20, 30, 6, 2, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(288, -4, 0, 28, 0, 0, static_cast<uint8_t>(State::PRIMED)));

    uint8_t buf[kFileBytes] = {};
    ASSERT_TRUE(encodeFile(h, buf));
    History out;
    ASSERT_TRUE(decodeFile(buf, sizeof buf, out));
    EXPECT_EQ(out.count, 2u);
    EXPECT_EQ(out.drainedSlowerPct, 5u);
    EXPECT_EQ(out.baselineStartIdx, 2u);
    EXPECT_EQ(std::memcmp(&h.e[0], &out.e[0], sizeof(Entry)), 0);
    EXPECT_EQ(std::memcmp(&h.e[1], &out.e[1], sizeof(Entry)), 0);
}

TEST(HistoryFile, OutOfRangeThresholdIsRejectedNotClamped)
{
    History h = withN(1, 300, static_cast<uint8_t>(State::NORMAL));
    h.drainedSlowerPct = 3;
    uint8_t buf[kFileBytes] = {};
    EXPECT_FALSE(encodeFile(h, buf));

    h.drainedSlowerPct = 16;
    EXPECT_FALSE(encodeFile(h, buf));
}

// ---- threshold + baseline ---------------------------------------------------

TEST(Readiness, ThresholdSettingTurnsSixPercentIntoDrained)
{
    History h = withN(3, 300, static_cast<uint8_t>(State::NORMAL));
    EXPECT_EQ(assess(h, 318, 0, 30, 8).state, State::NORMAL);   // default 10 %
    h.drainedSlowerPct = 5;
    const Reading r = assess(h, 318, 0, 30, 8);
    EXPECT_EQ(r.deltaPct, 6);
    EXPECT_EQ(r.state, State::DRAINED);

    uint8_t buf[kFileBytes] = {};
    ASSERT_TRUE(encodeFile(h, buf));
    History out;
    ASSERT_TRUE(decodeFile(buf, sizeof buf, out));
    EXPECT_EQ(out.drainedSlowerPct, 5u);
    EXPECT_EQ(assess(out, 318, 0, 30, 8).state, State::DRAINED);
}

TEST(Readiness, DrainedTestsDoNotDragTheBaselineUp)
{
    History h;
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.push(entry(330, 10, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(335, 11, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(340, 13, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(345, 15, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));

    EXPECT_EQ(baselineMs(h), 300u);
    const Reading r = assess(h, 349, 0, 30, 8);
    EXPECT_EQ(r.deltaPct, 16);
    EXPECT_EQ(r.state, State::DRAINED);
}

TEST(Readiness, FallsBackToAllWhenFewerThanThreeRestedTestsExist)
{
    History h;
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(330, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    h.push(entry(340, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::DRAINED)));
    EXPECT_EQ(baselineMs(h), 330u);
}

TEST(Readiness, ResetStartsCalibrationButKeepsTrendBars)
{
    History h = withN(5, 300, static_cast<uint8_t>(State::NORMAL));
    h.baselineStartIdx = h.count;
    EXPECT_EQ(baselineMs(h), 0u);

    Presenter p;
    p.setHistory(h);
    p.press(Button::L1, 0);
    EXPECT_EQ(p.frame(0).layout, Layout::TREND);
    EXPECT_EQ(p.frame(0).barCount, 5u);          // old runs stay visible

    h.push(entry(310, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.push(entry(320, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    EXPECT_EQ(baselineMs(h), 0u);                // 2 of 3
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    EXPECT_EQ(baselineMs(h), 310u);              // only the new slice
}

TEST(Readiness, RingBufferRolloverKeepsTheResetPoint)
{
    History h = withN(kMaxHistory, 300, static_cast<uint8_t>(State::NORMAL));
    h.baselineStartIdx = static_cast<uint8_t>(kMaxHistory);
    h.push(entry(310, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    EXPECT_EQ(h.count, kMaxHistory);
    EXPECT_EQ(h.baselineStartIdx, 13u);
    EXPECT_EQ(h.activeCount(), 1u);
    h.push(entry(320, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.push(entry(330, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    EXPECT_EQ(h.activeCount(), 3u);
    EXPECT_EQ(baselineMs(h), 320u);
}

// ---- B2: backlight policy ---------------------------------------------------

TEST(Backlight, SessionPulsesBeforeWaitAndAfterEveryTrial)
{
    Presenter p;
    uint32_t  ms = 0;
    EXPECT_FALSE(p.takeBacklight(ms));           // intro leaves the display alone

    p.press(Button::R1, 0);
    ASSERT_TRUE(p.takeBacklight(ms));
    EXPECT_EQ(ms, 15000u);
    EXPECT_EQ(p.frame(0).layout, Layout::WAIT);

    uint32_t now = 0;
    for (int i = 0; i < 1300 && !eq(p.frame(now).title, "GO"); ++i) {
        now += 10;
        p.tick(now);
    }
    ASSERT_TRUE(eq(p.frame(now).title, "GO"));
    now += 250;
    p.press(Button::L1, now);
    for (int i = 0; i < 200 && p.frame(now).layout != Layout::WAIT; ++i) {
        now += 10;
        p.tick(now);
    }
    ASSERT_EQ(p.frame(now).layout, Layout::WAIT);
    ASSERT_TRUE(p.takeBacklight(ms));             // re-armed for the next wait
    EXPECT_EQ(ms, 15000u);
}

TEST(Backlight, RestoresOnFinishAndAbortButNotOnIntro)
{
    Session r;
    r.finish(250);
    ASSERT_EQ(r.p.frame(r.now).layout, Layout::RESULT);
    uint32_t ms = 0;
    ASSERT_TRUE(r.p.takeBacklight(ms));           // may be the last WAIT's pulse
    while (r.p.takeBacklight(ms)) {}
    // The result transition queues the restore after the final re-arm.
    r.p.press(Button::R2, r.now);                 // back to intro, not exit
    EXPECT_EQ(r.p.frame(r.now).layout, Layout::INTRO);
    EXPECT_FALSE(r.p.takeBacklight(ms));          // intro is silent

    Presenter a;
    a.press(Button::R1, 0);
    ASSERT_TRUE(a.takeBacklight(ms));
    a.press(Button::R2, 0);
    ASSERT_TRUE(a.takeBacklight(ms));
    EXPECT_EQ(ms, 5000u);
    EXPECT_EQ(a.frame(0).layout, Layout::INTRO);

    Presenter s;
    s.press(Button::L2, 0);                        // settings
    EXPECT_EQ(s.frame(0).layout, Layout::SETTINGS);
    EXPECT_FALSE(s.takeBacklight(ms));
}

// ---- B3: history detail survives exit ---------------------------------------

TEST(History, ReopenedRunShowsIdenticalSummary)
{
    History saved;
    saved.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    saved.push(entry(320, 7, 3, 30, 1, 1, static_cast<uint8_t>(State::NORMAL)));
    saved.push(entry(349, 16, 20, 30, 6, 2, static_cast<uint8_t>(State::DRAINED)));

    uint8_t buf[kFileBytes] = {};
    ASSERT_TRUE(encodeFile(saved, buf));
    History onDisk;
    ASSERT_TRUE(decodeFile(buf, sizeof buf, onDisk));

    Presenter p;
    p.setHistory(onDisk);
    p.press(Button::L1, 0);                        // intro -> HISTORY trend
    ASSERT_EQ(p.frame(0).layout, Layout::TREND);
    EXPECT_EQ(p.frame(0).sel, 2);                  // newest selected
    p.press(Button::R1, 0);                        // open details
    const Frame f = p.frame(0);
    ASSERT_EQ(f.layout, Layout::DETAILS);
    EXPECT_TRUE(eq(f.label, "TEST 3 OF 3"));
    EXPECT_TRUE(eq(f.big, "349"));
    EXPECT_TRUE(eq(f.sub, "lapses 6 of 30"));
    EXPECT_TRUE(eq(f.sub2, "early 2"));
    EXPECT_TRUE(eq(f.sub3, "vs normal +16%"));

    p.press(Button::L1, 0);                        // older run
    const Frame older = p.frame(0);
    EXPECT_TRUE(eq(older.label, "TEST 2 OF 3"));
    EXPECT_TRUE(eq(older.big, "320"));
    EXPECT_TRUE(eq(older.sub, "lapses 1 of 30"));
    EXPECT_TRUE(eq(older.sub3, "vs normal +7%"));

    p.press(Button::R2, 0);
    EXPECT_EQ(p.frame(0).layout, Layout::TREND);
    p.press(Button::R2, 0);
    EXPECT_EQ(p.frame(0).layout, Layout::INTRO);
}

TEST(History, MigratedEntryShowsUnknownInsteadOfZero)
{
    History h;
    h.push(entry(300, 0, 0, 30, 0, 0, static_cast<uint8_t>(State::NORMAL)));
    h.e[0] = entry(300, kDeltaUnknown, 0, kCountUnknown, kCountUnknown, kCountUnknown,
                   static_cast<uint8_t>(State::NORMAL));
    Presenter p;
    p.setHistory(h);
    p.press(Button::L1, 0);
    p.press(Button::R1, 0);
    const Frame f = p.frame(0);
    EXPECT_TRUE(eq(f.sub, "lapses --"));
    EXPECT_TRUE(eq(f.sub2, "early --"));
    EXPECT_TRUE(eq(f.sub3, "vs normal --"));
}

TEST(History, ResultBackReturnsToIntroAndIntroBackExits)
{
    Session r;
    r.finish(250);
    ASSERT_EQ(r.p.frame(r.now).layout, Layout::RESULT);
    EXPECT_FALSE(r.p.press(Button::R2, r.now).exit);
    EXPECT_EQ(r.p.frame(r.now).layout, Layout::INTRO);
    EXPECT_TRUE(r.p.press(Button::R2, r.now).exit);
}

// ---- B1: settings screen ----------------------------------------------------

TEST(Settings, ThresholdAdjustsInOnePercentStepsAndStopsAtTheBounds)
{
    Presenter p;
    p.press(Button::L2, 0);                        // intro -> settings
    ASSERT_EQ(p.frame(0).layout, Layout::SETTINGS);
    EXPECT_TRUE(eq(p.frame(0).big, "10%"));

    uint8_t pct = 0;
    EXPECT_FALSE(p.takeSettings(pct));
    p.press(Button::R1, 0);
    ASSERT_TRUE(p.takeSettings(pct));
    EXPECT_EQ(pct, 11u);
    EXPECT_TRUE(eq(p.frame(0).big, "11%"));

    for (int i = 0; i < 20; ++i) p.press(Button::R1, 0);
    EXPECT_TRUE(eq(p.frame(0).big, "15%"));
    while (p.takeSettings(pct)) {}
    for (int i = 0; i < 30; ++i) p.press(Button::L1, 0);
    EXPECT_TRUE(eq(p.frame(0).big, "4%"));
    ASSERT_TRUE(p.takeSettings(pct));
    EXPECT_EQ(pct, 4u);
}

TEST(Settings, AnyThresholdKeyCancelsArmedResetEvenAtBound)
{
    History h = withN(5, 300, static_cast<uint8_t>(State::NORMAL));
    Presenter p;
    p.setHistory(h);
    p.press(Button::L2, 0);                        // settings
    p.press(Button::L2, 0);                        // arm
    uint8_t pct = 0;
    p.press(Button::L1, 0);                        // adjust: must cancel the arm
    while (p.takeSettings(pct)) {}
    p.press(Button::L2, 0);                        // this only re-arms
    EXPECT_FALSE(p.takeReset());

    for (int i = 0; i < 20; ++i) p.press(Button::L1, 0);   // at the 4 % bound
    while (p.takeSettings(pct)) {}
    p.press(Button::L2, 0);                        // arm
    p.press(Button::L1, 0);                        // no change, still cancels
    p.press(Button::L2, 0);                        // re-arm only
    EXPECT_FALSE(p.takeReset());
    EXPECT_TRUE(eq(p.frame(0).sub3, "press L2 again"));
}

TEST(Settings, ResetNeedsTwoPressesAndStartsANewSlice)
{
    History h = withN(5, 300, static_cast<uint8_t>(State::NORMAL));
    Presenter p;
    p.setHistory(h);
    p.press(Button::L2, 0);                        // settings
    p.press(Button::L2, 0);                        // arm only
    EXPECT_FALSE(p.takeReset());
    ASSERT_EQ(p.frame(0).layout, Layout::SETTINGS);
    EXPECT_TRUE(eq(p.frame(0).sub3, "press L2 again"));

    p.press(Button::L2, 100);                       // confirm
    EXPECT_TRUE(p.takeReset());
    EXPECT_TRUE(eq(p.frame(100).sub3, "baseline reset"));
    EXPECT_EQ(p.history().baselineStartIdx, p.history().count);
    p.press(Button::R2, 100);
    EXPECT_EQ(p.frame(100).layout, Layout::INTRO);
    EXPECT_EQ(p.frame(100).big[0], '0');            // 0/3 calibration, old bars stay
}
