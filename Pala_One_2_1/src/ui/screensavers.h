#ifndef PALA_UI_SCREENSAVERS_H
#define PALA_UI_SCREENSAVERS_H

#include "src/pure/arduino_compat.h"  // uint8_t, size_t

// ============================================================================
//  Multi-screensaver module — owns the rotation of 1-bit XBM images shown
//  on the e-ink before deep sleep.
//
//  Storage:
//    /screensavers/0.bin … /screensavers/19.bin   rotation slots (3904 bytes each)
//    /sleep.bin                                   legacy single image (kept as fallback)
//
//  Each slot file is exactly SCREENSAVER_BYTES (250x122 px, 1-bit, LSB-first,
//  32 bytes per row — same XBitmap format the e-ink driver consumes).
//
//  Mode (NVS key `cfg_ss_mode`):
//    Single   draw /sleep.bin if present; otherwise yield to the built-in icon
//    Cycle    advance through populated slots in order, persisted across sleeps
//    Shuffle  random round-robin (shuffle bag) through all populated slots
//             without repeating until every slot has been shown
//
//  Sleep.cpp's drawSleepScreen() calls drawNext() first. If that returns
//  false (no slots populated or mode is Single), Sleep.cpp falls back to
//  /sleep.bin or the built-in icon.
// ============================================================================
namespace Screensavers {

constexpr int MAX_SLOTS              = 20;
constexpr int SCREENSAVER_BYTES      = 3904;   // 250 * 122 / 8, 1-bit packed
constexpr int SCREENSAVER_GRAY_BYTES = 7808;   // 2 x 3904, 2-bit (4-level) packed

inline constexpr bool isValidSize(size_t sz) {
  return sz == static_cast<size_t>(SCREENSAVER_BYTES) ||
         sz == static_cast<size_t>(SCREENSAVER_GRAY_BYTES);
}

enum class Mode : uint8_t { Single = 0, Cycle = 1, Shuffle = 2 };

enum class DrawResult : uint8_t {
  None = 0,             // no screensaver available; draw fallback icon
  RenderedToCanvas = 1, // 1-bit XBM drawn to gfx; caller flushes display.update()
  RenderedDirect = 2,   // 4-gray already flushed directly to the panel
};

// Read persisted mode + rotation pointer + last-shown slot from NVS into
// the module's internal state. Call once from setup() after `prefs.begin`.
void loadSettings();

// Apply + persist the rotation mode.
void  setMode(Mode m);
Mode  currentMode();

// Render the next screensaver image. For 1-bit images, emits pixels into the
// prepared `gfx` framebuffer and returns RenderedToCanvas. For 4-gray images
// on v1.2, renders directly to the e-ink (including the lock badge if requested)
// and returns RenderedDirect.
DrawResult drawNext(bool withLockBadge = false);

// Live preview onto the e-ink display (used by the web UI during Upload mode).
bool previewBuffer(const uint8_t* data, size_t len);
bool previewSlot(int slot);
bool previewSingle();

// ---- Editor API: slot enumeration + R/W -------------------------------------

// True if /screensavers/<slot>.bin exists with a valid size (1-bit or 4-gray).
bool slotExists(int slot);

// Number of slots currently populated (0..MAX_SLOTS).
int populatedCount();

// Index of the first unpopulated slot in [0, MAX_SLOTS), or -1 if all full.
int firstFreeSlot();

// Read slot bytes into `out` (must hold at least SCREENSAVER_GRAY_BYTES).
// Returns the number of bytes read (SCREENSAVER_BYTES or SCREENSAVER_GRAY_BYTES),
// or 0 if the slot does not exist or has an invalid size.
size_t readSlot(int slot, uint8_t out[SCREENSAVER_GRAY_BYTES]);

// Read /sleep.bin into `out`. Returns SCREENSAVER_BYTES, SCREENSAVER_GRAY_BYTES, or 0.
size_t readSingle(uint8_t out[SCREENSAVER_GRAY_BYTES]);

// Promote a freshly-uploaded temp file to slot `slot`. The temp file is
// expected to be exactly SCREENSAVER_BYTES; on success the rotation
// pointer is reset so the new slot enters the cycle on the next sleep.
// Returns true on success (caller may report it to the user); on failure,
// leaves the existing slot untouched and removes the temp file.
bool installFromTemp(int slot, const String& tmpPath);

// Remove /screensavers/<slot>.bin if present + reset the rotation pointer.
// No-op if the slot isn't populated.
void deleteSlot(int slot);

// Slot's on-disk path. Exposed so the upload handler can stage to a sibling
// `.tmp` then call `installFromTemp`.
String slotPath(int slot);

}  // namespace Screensavers

#endif  // PALA_UI_SCREENSAVERS_H
