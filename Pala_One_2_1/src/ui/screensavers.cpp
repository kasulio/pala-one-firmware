#include "src/ui/screensavers.h"

#include <esp_random.h>

#include "src/config.h"
#include "src/hal/display.h"   // gfx
#include "src/pure/grayscale_pack.h"
#include "src/pure/screensaver_shuffle.h"
#include "src/state.h"         // FS, prefs
#include "src/ui/lock.h"
#include "src/ui/screen_settings.h"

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
  bool ok = isValidSize(f.size());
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

static size_t readImageFile(const String& path, uint8_t out[SCREENSAVER_GRAY_BYTES]) {
  File f = FS.open(path, "r");
  if (!f) return 0;
  const size_t sz = f.size();
  if (!isValidSize(sz)) {
    f.close();
    return 0;
  }
  const size_t got = f.read(out, sz);
  f.close();
  return got == sz ? sz : 0;
}

size_t readSlot(int slot, uint8_t out[SCREENSAVER_GRAY_BYTES]) {
  if (slot < 0 || slot >= MAX_SLOTS) return 0;
  return readImageFile(slotPath(slot), out);
}

size_t readSingle(uint8_t out[SCREENSAVER_GRAY_BYTES]) {
  return readImageFile(String("/sleep.bin"), out);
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

static DrawResult renderLoaded(const uint8_t* data, size_t len, bool withLockBadge) {
#if !defined(DISPLAY_V1_1) && !defined(PALA_SIM)
  if (len == static_cast<size_t>(SCREENSAVER_GRAY_BYTES)) {
    static uint8_t ramNew[Grayscale4::kPanelRamBytes];
    static uint8_t ramOld[Grayscale4::kPanelRamBytes];
    const bool badge = withLockBadge && Lock::iconEnabled();
    Grayscale4::packXbmPlanesToPanelRam(
        data, data + SCREENSAVER_BYTES,
        ScreenSettings::isScreenFlipped(), badge,
        ramNew, ramOld);
    display.drawGray4(ramNew, ramOld);
    return DrawResult::RenderedDirect;
  }
#else
  (void)len;
  (void)withLockBadge;
#endif
  // 1-bit XBM (or graceful MSB-plane fallback on v1.1 / simulator).
  gfx.fillScreen(1);
  gfx.drawXBitmap(0, 0, data, SCREEN_W, SCREEN_H, 0);
  return DrawResult::RenderedToCanvas;
}

bool previewBuffer(const uint8_t* data, size_t len) {
  if (!data || !isValidSize(len)) return false;
  ScopedNormalPolarity normalPolarity;
  display.setDarkBorder(false);
  const DrawResult r = renderLoaded(data, len, false);
  if (r == DrawResult::RenderedToCanvas) {
    display.fastmodeOff();
    beginPageCanvas(false);
    gfx.fillScreen(1);
    gfx.drawXBitmap(0, 0, data, SCREEN_W, SCREEN_H, 0);
    display.update();
  }
  display.setDarkBorder(ScreenSettings::darkModeEnabled());
  return true;
}

bool previewSlot(int slot) {
  static uint8_t buf[SCREENSAVER_GRAY_BYTES];
  const size_t len = readSlot(slot, buf);
  return len > 0 && previewBuffer(buf, len);
}

bool previewSingle() {
  static uint8_t buf[SCREENSAVER_GRAY_BYTES];
  const size_t len = readSingle(buf);
  return len > 0 && previewBuffer(buf, len);
}

DrawResult drawNext(bool withLockBadge) {
  static uint8_t buf[SCREENSAVER_GRAY_BYTES];

  if (s_mode == Mode::Single) {
    const size_t len = readSingle(buf);
    if (len == 0) return DrawResult::None;
    return renderLoaded(buf, len, withLockBadge);
  }

  int slots[MAX_SLOTS];
  int count = collectSlots(slots);
  if (count == 0) return DrawResult::None;

  int pick;
  uint32_t nextSeenMask = s_seenMask;
  if (s_mode == Mode::Shuffle) {
    uint32_t populatedMask = 0u;
    for (int i = 0; i < count; i++) {
      populatedMask |= (1u << static_cast<unsigned>(slots[i]));
    }
    const ShufflePick sp = pickShuffleSlot(populatedMask, s_seenMask, s_lastShown, esp_random());
    if (sp.pick < 0) return DrawResult::None;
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

  const size_t len = readSlot(pick, buf);
  if (len == 0) return DrawResult::None;

  s_lastShown = pick;
  prefs.putInt(kKeyLastShown, pick);
  if (s_mode == Mode::Shuffle) {
    s_seenMask = nextSeenMask;
    prefs.putUInt(kKeySeenMask, s_seenMask);
  }

  return renderLoaded(buf, len, withLockBadge);
}

}  // namespace Screensavers
