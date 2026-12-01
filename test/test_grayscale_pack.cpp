#include "test_framework.h"
#include "pure/grayscale_pack.h"

#include <stdint.h>
#include <string.h>

namespace {

uint8_t readPanelGrayPixel(const uint8_t ramNew[Grayscale4::kPanelRamBytes],
                           const uint8_t ramOld[Grayscale4::kPanelRamBytes],
                           int lx, int ly, bool flipped) {
  const int px = flipped ? ly : ((Grayscale4::kScreenH - 1) - ly);
  const int py = flipped ? ((Grayscale4::kScreenW - 1) - lx) : lx;
  const int idx = py * Grayscale4::kPanelRowBytes + (px >> 3);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));
  const uint8_t newBit = (ramNew[idx] & mask) ? 1u : 0u;
  const uint8_t oldBit = (ramOld[idx] & mask) ? 1u : 0u;
  return static_cast<uint8_t>((newBit << 1) | oldBit);
}

}  // namespace

TEST_CASE("Tuned 4-gray LUT encodes expected VSH1/VSH2 phases and frame timings") {
  uint8_t lut[Grayscale4::kLutBytes];
  Grayscale4::fillTunedLut(lut);
  CHECK_EQ((int)lut[0], 0x54);   // Black: VSH1 x3
  CHECK_EQ((int)lut[12], 0xC0);  // Light Gray: VSH2 x1
  CHECK_EQ((int)lut[24], 0xF0);  // Dark Gray: VSH2 x2
  CHECK_EQ((int)lut[36], 0x00);  // White: VSS
  CHECK_EQ((int)lut[48], 0x00);  // VCOM DC
  CHECK_EQ((int)lut[60], 2);     // TP0A (Light)
  CHECK_EQ((int)lut[61], 6);     // TP0B (Dark)
  CHECK_EQ((int)lut[63], 14);    // TP0C (Black)
}

TEST_CASE("packXbmPlanesToPanelRam maps all 4 gray levels in normal and flipped orientations") {
  uint8_t msb[Grayscale4::kPlaneBytes];
  uint8_t lsb[Grayscale4::kPlaneBytes];
  memset(msb, 0, sizeof(msb));
  memset(lsb, 0, sizeof(lsb));

  // Set 4 pixels at row 0, cols 0..3 to levels 0, 1, 2, 3.
  // level 0 (0,0), level 1 (0,1), level 2 (1,0), level 3 (1,1).
  lsb[0] = 0b00001010;  // cols 1 and 3
  msb[0] = 0b00001100;  // cols 2 and 3

  for (bool flipped : {false, true}) {
    uint8_t ramNew[Grayscale4::kPanelRamBytes];
    uint8_t ramOld[Grayscale4::kPanelRamBytes];
    Grayscale4::packXbmPlanesToPanelRam(msb, lsb, flipped, false, ramNew, ramOld);

    CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 0, 0, flipped), 0);
    CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 1, 0, flipped), 1);
    CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 2, 0, flipped), 2);
    CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 3, 0, flipped), 3);
  }
}

TEST_CASE("stampLockBadge overlays pure black pill and white padlock glyph in top-right") {
  uint8_t msb[Grayscale4::kPlaneBytes];
  uint8_t lsb[Grayscale4::kPlaneBytes];
  // Fill entire image with Light Gray (level 2: msb=1, lsb=0).
  memset(msb, 0xFF, sizeof(msb));
  memset(lsb, 0x00, sizeof(lsb));

  uint8_t ramNew[Grayscale4::kPanelRamBytes];
  uint8_t ramOld[Grayscale4::kPanelRamBytes];
  Grayscale4::packXbmPlanesToPanelRam(msb, lsb, false, true, ramNew, ramOld);

  // Top-left remains untouched Light Gray (2).
  CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 0, 0, false), 2);
  // Top-right badge box (boxX = 250 - 15 - 2 = 233, boxY = 2):
  // Outer bleed at (232, 1) is pure White (3).
  CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 232, 1, false), 3);
  // Pill corner at (233, 2) is pure Black (0).
  CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 233, 2, false), 0);
  // Padlock body at (237, 8) is pure White (3), keyhole at (240, 10) is pure Black (0).
  CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 237, 8, false), 3);
  CHECK_EQ((int)readPanelGrayPixel(ramNew, ramOld, 240, 10, false), 0);
}
