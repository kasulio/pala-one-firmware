#ifndef PALA_PURE_SCREENSAVER_SHUFFLE_H
#define PALA_PURE_SCREENSAVER_SHUFFLE_H

#include <stdint.h>

// ============================================================================
//  Shuffle-bag screensaver selection (sampling without replacement).
//
//  Given a bitmask of currently populated slots (bits 0..31), a bitmask of
//  slots already shown in the current round, the last-shown slot index (or -1),
//  and a random uint32_t value:
//    - Draws uniformly from populated slots not yet marked in `seenMask`.
//    - When all populated slots have been seen, starts a fresh round
//      (`nextSeenMask = 0`) and excludes `lastShown` (when 2+ slots are
//      populated) so the new round never immediately repeats the previous
//      round's final image.
//    - Returns `pick = -1` if `populatedMask == 0`.
// ============================================================================

struct ShufflePick {
  int pick;               // chosen slot index [0..31], or -1 if none populated
  uint32_t nextSeenMask;  // updated bitmask of slots shown in the current round
};

inline ShufflePick pickShuffleSlot(uint32_t populatedMask, uint32_t seenMask,
                                   int lastShown, uint32_t randVal) {
  if (populatedMask == 0u) return {-1, 0u};

  // Prune any stale bits for slots that are no longer populated.
  uint32_t effectiveSeen = seenMask & populatedMask;
  uint32_t candidates = populatedMask & ~effectiveSeen;

  if (candidates == 0u) {
    // Completed a full round over all populated slots — start a new bag.
    effectiveSeen = 0u;
    candidates = populatedMask;
    // Avoid back-to-back repeat across the round boundary when 2+ slots exist.
    if (lastShown >= 0 && lastShown < 32) {
      const uint32_t withoutLast = candidates & ~(1u << static_cast<unsigned>(lastShown));
      if (withoutLast != 0u) candidates = withoutLast;
    }
  }

  int slots[32];
  int count = 0;
  for (int i = 0; i < 32; ++i) {
    if ((candidates & (1u << static_cast<unsigned>(i))) != 0u) {
      slots[count++] = i;
    }
  }

  const int pick = slots[static_cast<int>(randVal % static_cast<uint32_t>(count))];
  const uint32_t nextSeen = effectiveSeen | (1u << static_cast<unsigned>(pick));
  return {pick, nextSeen};
}

#endif  // PALA_PURE_SCREENSAVER_SHUFFLE_H
