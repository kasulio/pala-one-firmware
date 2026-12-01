#ifndef PALA_PURE_GRAYSCALE_PACK_H
#define PALA_PURE_GRAYSCALE_PACK_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ============================================================================
//  4-level grayscale screensaver packing & SSD1680/SSD1682 waveform LUT.
//
//  On-disk 4-gray screensaver format (7808 bytes = 2 x 3904 bytes):
//    planeMsb[0..3903] : 250x122 1-bit XBM (32 bytes/row, LSB-first)
//                        bit=1 for Light Gray (2) & White (3)
//                        bit=0 for Black (0) & Dark Gray (1)
//    planeLsb[0..3903] : 250x122 1-bit XBM (32 bytes/row, LSB-first)
//                        bit=1 for Dark Gray (1) & White (3)
//                        bit=0 for Black (0) & Light Gray (2)
//
//  Plane 0 alone is a valid 1-bit XBM thresholded at 50%, so panels without a
//  custom 4-gray LUT (e.g. Wireless Paper v1.1 or the host simulator) can fall
//  back to drawing planeMsb directly via drawXBitmap().
// ============================================================================

namespace Grayscale4 {

constexpr int kScreenW = 250;
constexpr int kScreenH = 122;
constexpr int kXbmRowBytes = 32;
constexpr int kPlaneBytes = kXbmRowBytes * kScreenH;  // 3904
constexpr int kGray4Bytes = kPlaneBytes * 2;          // 7808

constexpr int kPanelW = 128;                          // native portrait width
constexpr int kPanelH = 250;                          // native portrait height
constexpr int kPanelRowBytes = kPanelW / 8;           // 16
constexpr int kPanelRamBytes = kPanelRowBytes * kPanelH;  // 4000

constexpr size_t kLutBytes = 153;

// Build the tuned 153-byte SSD1680/SSD1682 4-level grayscale LUT (command 0x32).
// Starting from a clean white full-refresh baseline (factory OTP):
//   - White      (11): 0 ticks
//   - Light Gray (10): 2 ticks of VSH2
//   - Dark Gray  (01): 2 + 6 = 8 ticks of VSH2
//   - Black      (00): 2 + 6 + 14 = 22 ticks of VSH1
// Uses factory OTP voltages (VSH1/VSH2/VSL/VCOM) without overriding them.
inline void fillTunedLut(uint8_t out[kLutBytes]) {
  memset(out, 0, kLutBytes);
  // Phase packing: 2 bits per phase (A, B, C, D) -> 0=VSS, 1=VSH1, 2=VSL, 3=VSH2.
  out[0]  = 0x54u;  // LUT0 (00 Black):      VSH1, VSH1, VSH1, VSS
  out[12] = 0xC0u;  // LUT1 (10 Light Gray): VSH2, VSS,  VSS,  VSS
  out[24] = 0xF0u;  // LUT2 (01 Dark Gray):  VSH2, VSH2, VSS,  VSS
  out[36] = 0x00u;  // LUT3 (11 White):      VSS,  VSS,  VSS,  VSS
  out[48] = 0x00u;  // LUT4 (VCOM):          VCOM DC

  // Group 0 frame counts: TP0A=2, TP0B=6, SR0AB=0, TP0C=14, TP0D=0, SR0CD=0, RP0=0
  out[60] = 2u;
  out[61] = 6u;
  out[62] = 0u;
  out[63] = 14u;
}

inline void setPanelGrayPixel(uint8_t ramNew[kPanelRamBytes], uint8_t ramOld[kPanelRamBytes],
                              int lx, int ly, uint8_t level, bool flipped) {
  if (lx < 0 || lx >= kScreenW || ly < 0 || ly >= kScreenH) return;
  const int px = flipped ? ly : ((kScreenH - 1) - ly);
  const int py = flipped ? ((kScreenW - 1) - lx) : lx;
  const int idx = py * kPanelRowBytes + (px >> 3);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));

  if (level >= 2u) ramNew[idx] |= mask;
  else ramNew[idx] &= static_cast<uint8_t>(~mask);

  if (level == 1u || level == 3u) ramOld[idx] |= mask;
  else ramOld[idx] &= static_cast<uint8_t>(~mask);
}

// Stamp the same 15x13 white-on-black padlock badge drawn by Sleep::drawLockBadge()
// onto the packed 4-gray RAM buffers (pure black=0 / white=3).
inline void stampLockBadge(uint8_t ramNew[kPanelRamBytes], uint8_t ramOld[kPanelRamBytes],
                           bool flipped) {
  constexpr int iconW = 7;
  constexpr int iconH = 9;
  constexpr int padX = 4;
  constexpr int padY = 2;
  constexpr int boxW = padX + iconW + padX;  // 15
  constexpr int boxH = padY + iconH + padY;  // 13
  constexpr int boxX = kScreenW - boxW - 2;
  constexpr int boxY = 2;

  // White 1px outer border bleed
  for (int y = boxY - 1; y < boxY + boxH + 1; ++y) {
    for (int x = boxX - 1; x < boxX + boxW + 1; ++x) {
      setPanelGrayPixel(ramNew, ramOld, x, y, 3u, flipped);
    }
  }
  // Black pill fill
  for (int y = boxY; y < boxY + boxH; ++y) {
    for (int x = boxX; x < boxX + boxW; ++x) {
      setPanelGrayPixel(ramNew, ramOld, x, y, 0u, flipped);
    }
  }
  // Padlock glyph (white on black)
  constexpr int iconX = boxX + padX;
  constexpr int iconY = boxY + padY;
  constexpr int bodyY = iconY + 4;
  for (int y = bodyY; y < bodyY + 5; ++y) {
    for (int x = iconX; x < iconX + iconW; ++x) {
      setPanelGrayPixel(ramNew, ramOld, x, y, 3u, flipped);
    }
  }
  // Keyhole
  setPanelGrayPixel(ramNew, ramOld, iconX + 3, bodyY + 2, 0u, flipped);
  // Shackle
  for (int dy = 0; dy < 4; ++dy) {
    setPanelGrayPixel(ramNew, ramOld, iconX + 1, iconY + dy, 3u, flipped);
    setPanelGrayPixel(ramNew, ramOld, iconX + 5, iconY + dy, 3u, flipped);
  }
  setPanelGrayPixel(ramNew, ramOld, iconX + 2, iconY, 3u, flipped);
  setPanelGrayPixel(ramNew, ramOld, iconX + 3, iconY, 3u, flipped);
  setPanelGrayPixel(ramNew, ramOld, iconX + 4, iconY, 3u, flipped);
}

inline void packXbmPlanesToPanelRam(const uint8_t* planeMsb, const uint8_t* planeLsb,
                                    bool flipped, bool withLockBadge,
                                    uint8_t ramNew[kPanelRamBytes],
                                    uint8_t ramOld[kPanelRamBytes]) {
  memset(ramNew, 0xFF, kPanelRamBytes);
  memset(ramOld, 0xFF, kPanelRamBytes);

  for (int ly = 0; ly < kScreenH; ++ly) {
    const int rowOff = ly * kXbmRowBytes;
    for (int lx = 0; lx < kScreenW; ++lx) {
      const int byteIdx = rowOff + (lx >> 3);
      const uint8_t bit = static_cast<uint8_t>(1u << (lx & 7));
      const uint8_t msb = (planeMsb[byteIdx] & bit) ? 1u : 0u;
      const uint8_t lsb = (planeLsb[byteIdx] & bit) ? 1u : 0u;
      const uint8_t lvl = static_cast<uint8_t>((msb << 1) | lsb);
      setPanelGrayPixel(ramNew, ramOld, lx, ly, lvl, flipped);
    }
  }

  if (withLockBadge) {
    stampLockBadge(ramNew, ramOld, flipped);
  }
}

}  // namespace Grayscale4

#endif  // PALA_PURE_GRAYSCALE_PACK_H
