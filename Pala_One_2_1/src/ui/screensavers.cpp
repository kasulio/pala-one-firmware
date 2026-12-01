#include "src/ui/screensavers.h"

#include <esp_random.h>

#include "src/config.h"
#include "src/hal/display.h"   // gfx
#include "src/pure/screensaver_shuffle.h"
#include "src/state.h"         // FS, prefs

namespace Screensavers {

static_assert(MAX_SLOTS <= 32, "s_seenMask bitmask requires MAX_SLOTS <= 32");

// File-private state. Cached at loadSettings(); mutators below keep both
// the in-memory copy and the NVS value in sync.
static Mode     s_mode      = Mode::Single;
static int      s_cycleIdx  = 0;     // next slot index to use in Cycle order
static int      s_lastShown = -1;    // last slot shown (round-boundary anti-repeat)
static uint32_t s_seenMask  = 0u;    // slots already shown in current Shuffle round

// NVS keys — file-private; nothing outside this file should reference them.
static constexpr const char* kKeyMode      = "cfg_ss_mode";
static constexpr const char* kKeyCycleIdx  = "cfg_ss_idx";
static constexpr const char* kKeyLastShown = "cfg_ss_last";
static constexpr const char* kKeySeenMask  = "cfg_ss_seen";

static constexpr const char* kDir = "/screensavers";

static void ensureDir() {
  if (!FS.exists(kDir)) FS.mkdir(kDir);
}

String slotPath(int slot) {
  char buf[28];
  snprintf(buf, sizeof(buf), "%s/%d.bin", kDir, slot);
  return String(buf);
}

bool slotExists(int slot) {
  if (slot < 0 || slot >= MAX_SLOTS) return false;
  File f = FS.open(slotPath(slot), "r");
  if (!f) return false;
  bool ok = (f.size() == (size_t)SCREENSAVER_BYTES);
  f.close();
  return ok;
}

int populatedCount() {
  int n = 0;
  for (int i = 0; i < MAX_SLOTS; i++) if (slotExists(i)) n++;
  return n;
}

int firstFreeSlot() {
  for (int i = 0; i < MAX_SLOTS; i++) if (!slotExists(i)) return i;
  return -1;
}

bool readSlot(int slot, uint8_t out[SCREENSAVER_BYTES]) {
  if (slot < 0 || slot >= MAX_SLOTS) return false;
  File f = FS.open(slotPath(slot), "r");
  if (!f) return false;
  if (f.size() != (size_t)SCREENSAVER_BYTES) { f.close(); return false; }
  size_t got = f.read(out, SCREENSAVER_BYTES);
  f.close();
  return got == (size_t)SCREENSAVER_BYTES;
}

// Build a compact array of populated slot indices in ascending order.
// Caller-allocated; returns the count.
static int collectSlots(int outSlots[MAX_SLOTS]) {
  int n = 0;
  for (int i = 0; i < MAX_SLOTS; i++) {
    if (slotExists(i)) outSlots[n++] = i;
  }
  return n;
}

void loadSettings() {
  ensureDir();
  int m = prefs.getInt(kKeyMode, (int)Mode::Single);
  if (m < 0 || m > 2) m = (int)Mode::Single;
  s_mode = (Mode)m;
  s_cycleIdx  = prefs.getInt(kKeyCycleIdx, 0);
  if (s_cycleIdx < 0) s_cycleIdx = 0;
  s_lastShown = prefs.getInt(kKeyLastShown, -1);
  s_seenMask  = prefs.getUInt(kKeySeenMask, 0u);
}

void setMode(Mode m) {
  s_mode = m;
  prefs.putInt(kKeyMode, (int)m);
  // Reset rotation state so a fresh mode starts cleanly.
  s_cycleIdx = 0;
  s_seenMask = 0u;
  prefs.putInt(kKeyCycleIdx, 0);
  prefs.putUInt(kKeySeenMask, 0u);
}

Mode currentMode() { return s_mode; }

bool installFromTemp(int slot, const String& tmpPath) {
  if (slot < 0 || slot >= MAX_SLOTS) {
    if (FS.exists(tmpPath)) FS.remove(tmpPath);
    return false;
  }
  ensureDir();
  String dst = slotPath(slot);
  if (FS.exists(dst)) FS.remove(dst);
  if (!FS.rename(tmpPath, dst)) {
    if (FS.exists(tmpPath)) FS.remove(tmpPath);
    return false;
  }
  // New image enters the rotation on the next sleep. Resetting the cycle
  // pointer ensures the newly-populated slot is reached predictably; clearing
  // this slot's seen bit lets Shuffle show it in the current round without
  // discarding progress on the other slots.
  s_cycleIdx  = 0;
  s_seenMask &= ~(1u << static_cast<unsigned>(slot));
  if (s_lastShown == slot) s_lastShown = -1;
  prefs.putInt(kKeyCycleIdx, 0);
  prefs.putUInt(kKeySeenMask, s_seenMask);
  prefs.putInt(kKeyLastShown, s_lastShown);
  return true;
}

void deleteSlot(int slot) {
  if (slot < 0 || slot >= MAX_SLOTS) return;
  String p = slotPath(slot);
  if (FS.exists(p)) FS.remove(p);
  s_cycleIdx  = 0;
  s_seenMask &= ~(1u << static_cast<unsigned>(slot));
  if (s_lastShown == slot) s_lastShown = -1;
  prefs.putInt(kKeyCycleIdx, 0);
  prefs.putUInt(kKeySeenMask, s_seenMask);
  prefs.putInt(kKeyLastShown, s_lastShown);
}

bool drawNext() {
  if (s_mode == Mode::Single) {
    File sf = FS.open("/sleep.bin", "r");
    if (sf && sf.size() >= (size_t)SCREENSAVER_BYTES) {
      static uint8_t sleepBuf[SCREENSAVER_BYTES];
      sf.read(sleepBuf, SCREENSAVER_BYTES);
      sf.close();
      gfx.fillScreen(1);
      gfx.drawXBitmap(0, 0, sleepBuf, SCREEN_W, SCREEN_H, 0);
      return true;
    }
    if (sf) sf.close();
    return false;
  }

  int slots[MAX_SLOTS];
  int count = collectSlots(slots);
  if (count == 0) return false;

  int pick = slots[0];
  uint32_t nextSeenMask = s_seenMask;
  if (s_mode == Mode::Shuffle) {
    uint32_t populatedMask = 0u;
    for (int i = 0; i < count; i++) {
      populatedMask |= (1u << static_cast<unsigned>(slots[i]));
    }
    const ShufflePick sp = pickShuffleSlot(populatedMask, s_seenMask, s_lastShown, esp_random());
    if (sp.pick < 0) return false;
    pick = sp.pick;
    nextSeenMask = sp.nextSeenMask;
  } else {
    // Cycle: walk the populated set in order, persisted across deep sleeps
    // via the cycle-idx pref so the next wake picks up where we left off.
    int idx = s_cycleIdx;
    if (idx < 0 || idx >= count) idx = 0;
    pick = slots[idx];
    int nextIdx = (idx + 1) % count;
    s_cycleIdx = nextIdx;
    prefs.putInt(kKeyCycleIdx, nextIdx);
  }

  static uint8_t buf[SCREENSAVER_BYTES];
  if (!readSlot(pick, buf)) return false;

  s_lastShown = pick;
  prefs.putInt(kKeyLastShown, pick);
  if (s_mode == Mode::Shuffle) {
    s_seenMask = nextSeenMask;
    prefs.putUInt(kKeySeenMask, s_seenMask);
  }

  gfx.fillScreen(1);
  gfx.drawXBitmap(0, 0, buf, SCREEN_W, SCREEN_H, 0);
  return true;
}

}  // namespace Screensavers
