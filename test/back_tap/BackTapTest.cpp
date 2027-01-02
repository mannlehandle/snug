#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <utility>

#include "BackTapDetector.h"

namespace {
constexpr float ONE_G = 8192.0f;

// Plays 4 ms samples of a hand-held device into the detector.
class Reader {
 public:
  void sample(float x, float y, float z) {
    // A hand gives way to a tap, then brings the device back.
    const float sway = recoil * std::exp(-sinceKnockMs / 90.0f) * std::sin(sinceKnockMs * 0.025f);
    sinceKnockMs += 4.0f;
    y += sway * 0.6f;
    z += sway;
    std::normal_distribution<float> noise(0.0f, 0.01f);
    const auto raw = [&](const float g) {
      return static_cast<int16_t>(std::lround(std::fmin(std::fmax((g + noise(random)) * ONE_G, -32768.0f), 32767.0f)));
    };
    doubleTaps += detector.feed(raw(x), raw(y + std::sin(angle)), raw(z + std::cos(angle))) ? 1 : 0;
  }
  void rest(const int ms) {
    for (int t = 0; t < ms; t += 4) sample(0, 0, 0);
  }
  // A push of `g` that rings out within about 40 ms.
  void knock(const float g, const bool side = false) {
    recoil = g * give;
    sinceKnockMs = 0;
    for (int t = 0; t < 48; t += 4) {
      const float push = g * std::exp(-t / ringMs) * std::cos(t * 0.35f);
      sample(side ? push : push * 0.2f, push * 0.1f, side ? push * 0.2f : push);
    }
  }
  void tapTwice(const float g, const int gapMs = 200) {
    knock(g);
    rest(gapMs - 48);
    knock(g);
    rest(400);
  }

  BackTapDetector detector;
  std::mt19937 random{1};
  float ringMs = 10.0f;
  float give = 0.0f;  // how much the hand gives way, for each g of the tap
  float recoil = 0.0f;
  float sinceKnockMs = 0.0f;
  float angle = 0.8f;  // radians from lying flat
  int doubleTaps = 0;
};
}  // namespace

TEST(BackTap, DoubleTapCountsOnceFromEitherSideOfTheBoard) {
  for (const float g : {0.8f, -0.8f, 2.5f}) {
    for (const int gap : {125, 140, 200, 300, 400}) {
      Reader reader;
      reader.rest(300);
      reader.tapTwice(g, gap);
      EXPECT_EQ(reader.doubleTaps, 1) << g << " g, " << gap << " ms apart";
    }
  }
}

TEST(BackTap, BumpsFromSwitchingHandsDoNotCount) {
  // From a recording on a real Picco: two bumps about 100 ms apart. Real double taps were slower.
  for (const float g : {0.45f, 0.6f, 1.0f}) {
    Reader reader;
    reader.rest(300);
    reader.tapTwice(g, 100);
    EXPECT_EQ(reader.doubleTaps, 0) << g << " g";
  }
}

TEST(BackTap, ANudgeJustBeforeTheTapIsFine) {
  // From a recording on a real Picco: the tapping hand moves the reader first.
  for (const int nudgeMs : {4, 12, 20}) {
    Reader reader;
    reader.rest(300);
    for (int t = 0; t < nudgeMs; t += 4) reader.sample(0, 0, -0.105f);
    reader.tapTwice(-0.8f);
    EXPECT_EQ(reader.doubleTaps, 1) << nudgeMs << " ms";
  }
}

TEST(BackTap, AWobblyHandCanStillTap) {
  // From recordings on a real X4 Classic, which is rarely still in the hand.
  Reader reader;
  for (int pair = 0; pair < 5; ++pair) {
    for (int t = 0; t < 600; t += 4) reader.sample(0, 0, 0.09f * std::sin(t * 0.02f));
    reader.tapTwice(1.2f);
  }
  EXPECT_EQ(reader.doubleTaps, 5);
}

TEST(BackTap, LandingWhileTurningDoesNothing) {
  Reader reader;
  reader.rest(600);
  for (int t = 0; t < 400; t += 4) {
    reader.angle = 0.8f * (1.0f - t / 400.0f);
    reader.sample(0, 0, 0);
  }
  reader.angle = 0.0f;
  reader.tapTwice(1.0f);
  EXPECT_EQ(reader.doubleTaps, 0);
}

TEST(BackTap, LongRingingIsStillOneTap) {
  Reader reader;
  reader.ringMs = 22.0f;
  reader.rest(300);
  reader.knock(0.8f);
  reader.rest(600);
  EXPECT_EQ(reader.doubleTaps, 0);
  reader.tapTwice(0.8f, 180);
  EXPECT_EQ(reader.doubleTaps, 1);
}

TEST(BackTap, EveryDoubleTapInARowTurnsAPage) {
  Reader reader;
  reader.rest(300);
  for (int i = 0; i < 5; ++i) reader.tapTwice(0.8f);
  EXPECT_EQ(reader.doubleTaps, 5);
}

TEST(BackTap, SingleTapsAndSlowPairsDoNothing) {
  Reader reader;
  reader.rest(300);
  reader.tapTwice(0.8f, 800);
  reader.rest(1000);
  reader.knock(0.8f);
  reader.rest(1000);
  EXPECT_EQ(reader.doubleTaps, 0);
}

TEST(BackTap, KnocksOnTheEdgeDoNothing) {
  Reader reader;
  reader.rest(300);
  reader.knock(1.0f, /*side=*/true);
  reader.rest(150);
  reader.knock(1.0f, /*side=*/true);
  reader.rest(500);
  EXPECT_EQ(reader.doubleTaps, 0);
}

TEST(BackTap, WalkingAndShakingDoNothing) {
  Reader reader;
  for (int t = 0; t < 20000; t += 4) {
    const float step = 0.3f * std::sin(t * 0.0126f);  // two steps a second
    reader.sample(step * 0.3f, step, step * 0.5f);
  }
  for (int t = 0; t < 5000; t += 4) reader.sample(0, 0, 0.9f * std::sin(t * 0.05f));
  EXPECT_EQ(reader.doubleTaps, 0);
}

TEST(BackTap, PuttingTheReaderDownDoesNothing) {
  // One edge lands, then the other drops flat.
  for (const float tilt : {0.15f, 0.3f, 0.6f})
    for (const float g : {0.3f, 0.8f, 2.0f}) {
      Reader reader;
      reader.angle = tilt;
      reader.rest(300);
      reader.knock(g);
      reader.rest(150);
      reader.angle = 0;
      reader.knock(g);
      reader.rest(500);
      EXPECT_EQ(reader.doubleTaps, 0) << tilt << ", " << g;
    }
}

TEST(BackTap, FootstepsDoNothing) {
  for (const int stepMs : {450, 500, 600}) {
    Reader reader;
    for (int t = 0; t < 20000; t += 4) {
      const float sway = 0.2f * std::sin(t * 6.283f / stepMs);
      const float impact = 0.6f * std::exp(-(t % stepMs) / 15.0f);
      reader.sample(sway * 0.5f, sway, sway + impact);
    }
    EXPECT_EQ(reader.doubleTaps, 0) << stepMs;
  }
}

TEST(BackTap, LightAndHardTapsBothCount) {
  for (const float give : {0.0f, 0.1f, 0.2f}) {
    for (const float ringMs : {8.0f, 15.0f, 25.0f}) {
      for (const float g : {0.32f, 0.45f, 0.6f, 1.0f, 2.0f, 3.0f, 5.0f}) {
        for (const int gap : {130, 200, 300}) {
          Reader reader;
          reader.give = give;
          reader.ringMs = ringMs;
          reader.rest(300);
          reader.tapTwice(g, gap);
          EXPECT_EQ(reader.doubleTaps, 1) << g << " g, " << gap << " ms apart, ring " << ringMs << ", give " << give;
        }
      }
    }
  }
}

TEST(BackTap, UnevenPairsCount) {
  for (const auto& [first, second] : {std::pair{0.4f, 1.2f}, std::pair{1.2f, 0.5f}, std::pair{3.0f, 1.2f}}) {
    Reader reader;
    reader.give = 0.1f;
    reader.rest(300);
    reader.knock(first);
    reader.rest(150);
    reader.knock(second);
    reader.rest(400);
    EXPECT_EQ(reader.doubleTaps, 1) << first << " then " << second;
  }
}

TEST(BackTap, OneHardTapIsNotTwo) {
  for (const float g : {1.0f, 3.0f, 5.0f}) {
    for (const float ringMs : {10.0f, 25.0f}) {
      Reader reader;
      reader.give = 0.2f;
      reader.ringMs = ringMs;
      reader.rest(300);
      reader.knock(g);
      reader.rest(800);
      EXPECT_EQ(reader.doubleTaps, 0) << g << " g, ring " << ringMs;
    }
  }
}

TEST(BackTap, ABrushDoesNothing) {
  Reader reader;
  reader.rest(300);
  reader.tapTwice(0.06f);
  EXPECT_EQ(reader.doubleTaps, 0);
}

// A stiff case rings fast and dies away within a few milliseconds.
TEST(BackTap, FastSamplesCatchSharpKnocks) {
  std::mt19937 random{3};
  std::normal_distribution<float> noise(0.0f, 0.01f);
  std::uniform_real_distribution<float> phase(0.0f, 4.0f);
  int fast = 0;
  int slow = 0;
  constexpr int PAIRS = 200;
  for (int pair = 0; pair < PAIRS; ++pair) {
    BackTapDetector fastDetector;
    BackTapDetector slowDetector;
    const float start = phase(random);
    const float knocks[] = {400.0f + start, 600.0f + phase(random)};
    for (int ms = 0; ms < 1200; ++ms) {
      float z = 1.0f + noise(random);
      for (const float at : knocks) {
        const float t = static_cast<float>(ms) - at;
        if (t >= 0) z += 1.2f * std::exp(-t / 1.5f) * std::cos(t * 1.9f);
      }
      const auto raw = static_cast<int16_t>(z * ONE_G);
      fast += fastDetector.feedFast(0, 0, raw) ? 1 : 0;
      if (ms % 4 == 0) slow += slowDetector.feed(0, 0, raw) ? 1 : 0;
    }
  }
  EXPECT_GE(fast, PAIRS * 85 / 100);
  EXPECT_LT(slow, PAIRS / 2);
}
