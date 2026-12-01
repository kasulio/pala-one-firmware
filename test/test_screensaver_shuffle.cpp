#include "test_framework.h"
#include "pure/screensaver_shuffle.h"

#include <stdint.h>

namespace {

uint32_t nextRand(uint32_t& state) {
  // Deterministic xorshift32 for reproducible multi-round test sequences.
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

}  // namespace

TEST_CASE("Empty populated mask returns -1 and clears seen mask") {
  const ShufflePick sp = pickShuffleSlot(0u, 0xFFu, 2, 42u);
  CHECK_EQ(sp.pick, -1);
  CHECK_EQ(sp.nextSeenMask, 0u);
}

TEST_CASE("Single populated slot always returns that slot") {
  const uint32_t populated = 1u << 7;
  uint32_t seen = 0u;
  int last = -1;
  for (int i = 0; i < 5; ++i) {
    const ShufflePick sp = pickShuffleSlot(populated, seen, last, static_cast<uint32_t>(i));
    CHECK_EQ(sp.pick, 7);
    CHECK_EQ(sp.nextSeenMask, populated);
    seen = sp.nextSeenMask;
    last = sp.pick;
  }
}

TEST_CASE("Two populated slots strictly alternate across rounds") {
  const uint32_t populated = (1u << 2) | (1u << 19);
  uint32_t seen = 0u;
  int last = -1;
  for (int i = 0; i < 10; ++i) {
    // Even with a constant randVal = 0, round-boundary anti-repeat forces alternation.
    const ShufflePick sp = pickShuffleSlot(populated, seen, last, 0u);
    CHECK(sp.pick == 2 || sp.pick == 19);
    if (last != -1) CHECK(sp.pick != last);
    seen = sp.nextSeenMask;
    last = sp.pick;
  }
}

TEST_CASE("Shuffle bag visits all 20 slots once per round with no boundary repeats") {
  const int N = 20;
  const uint32_t populated = (1u << N) - 1u;
  uint32_t rng = 0x12345678u;
  uint32_t seen = 0u;
  int last = -1;

  for (int round = 0; round < 5; ++round) {
    uint32_t roundMask = 0u;
    for (int step = 0; step < N; ++step) {
      const ShufflePick sp = pickShuffleSlot(populated, seen, last, nextRand(rng));
      CHECK(sp.pick >= 0 && sp.pick < N);
      // Never immediately repeat across any step, including round boundaries.
      if (last != -1) CHECK(sp.pick != last);
      // Never repeat within the same round of N picks.
      const uint32_t bit = 1u << static_cast<unsigned>(sp.pick);
      CHECK_EQ(roundMask & bit, 0u);
      roundMask |= bit;
      seen = sp.nextSeenMask;
      last = sp.pick;
    }
    CHECK_EQ(roundMask, populated);
    CHECK_EQ(seen, populated);
  }
}

TEST_CASE("Non-contiguous slots and mid-round slot additions/deletions work cleanly") {
  // Sparse populated slots: 1, 5, 12.
  uint32_t populated = (1u << 1) | (1u << 5) | (1u << 12);
  uint32_t seen = 0u;
  int last = -1;

  // Pick two of the three slots.
  ShufflePick sp = pickShuffleSlot(populated, seen, last, 0u);
  CHECK_EQ(sp.pick, 1);
  seen = sp.nextSeenMask;
  last = sp.pick;

  sp = pickShuffleSlot(populated, seen, last, 0u);
  CHECK_EQ(sp.pick, 5);
  seen = sp.nextSeenMask;
  last = sp.pick;

  // Add slot 18 mid-round and delete slot 5 (already seen).
  populated = (1u << 1) | (1u << 12) | (1u << 18);
  // Stale bit for deleted slot 5 is still in `seen`; pickShuffleSlot must prune it.
  sp = pickShuffleSlot(populated, seen, last, 1u);
  CHECK_EQ(sp.pick, 18);
  CHECK_EQ(sp.nextSeenMask, (1u << 1) | (1u << 18));
  seen = sp.nextSeenMask;
  last = sp.pick;

  // Only slot 12 remains unseen in the current round.
  sp = pickShuffleSlot(populated, seen, last, 0u);
  CHECK_EQ(sp.pick, 12);
  CHECK_EQ(sp.nextSeenMask, populated);
}
