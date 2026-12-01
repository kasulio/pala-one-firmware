#include "src/hal/display.h"

#include <cstring>

#include "src/pure/grayscale_pack.h"

U8G2_FOR_ADAFRUIT_GFX u8g2;
HeltecGFXAdapter gfx(display);

// ============================================================================
//  Drawing primitives
// ============================================================================
void beginPageCanvas(bool clearMem) {
  if (clearMem) gfx.fillScreen(0);
  display.landscape();
  u8g2.setFontMode(1);
  u8g2.setForegroundColor(1);
  u8g2.setBackgroundColor(0);
}

// ============================================================================
//  Panel transfers
// ============================================================================
#if !defined(PALA_SIM)
namespace {
// GxEPD2's default clock for these panel families.
const SPISettings kFrameSpi(4000000, MSBFIRST, SPI_MODE0);
}  // namespace

void PalaEInkDisplay::PanelAccess::fillMemory(uint16_t color) {
  begin();
  std::memset(page_black, color == WHITE ? 0xFF : 0x00, page_bytecount);
}

void PalaEInkDisplay::PanelAccess::sendBuffer(uint8_t command, const uint8_t *data,
                                              uint16_t length) {
  sendCommand(command);
  display_spi->beginTransaction(kFrameSpi);
  digitalWrite(pin_dc, HIGH);
  digitalWrite(pin_cs, LOW);
  display_spi->writeBytes(data, length);
  digitalWrite(pin_cs, HIGH);
  display_spi->endTransaction();
}

void PalaEInkDisplay::PanelAccess::sendFill(uint8_t command, uint8_t value, uint16_t length) {
  sendCommand(command);
  display_spi->beginTransaction(kFrameSpi);
  digitalWrite(pin_dc, HIGH);
  digitalWrite(pin_cs, LOW);
  display_spi->writePattern(&value, 1, length);
  digitalWrite(pin_cs, HIGH);
  display_spi->endTransaction();
}

// Command sequences mirror the library's E0213A367 (SSD-style: 0x24 new,
// 0x26 old) and LCMEN2R13EFC1 (Fitipower: 0x13 new, 0x10 old) versions.
#if defined(DISPLAY_V1_1)
static constexpr uint8_t kNewRam = 0x13, kOldRam = 0x10;
#else
static constexpr uint8_t kNewRam = 0x24, kOldRam = 0x26;
#endif

void PalaEInkDisplay::PanelAccess::sendImageData() {
#if PALA_DIAGNOSTICS
  const uint32_t started = micros();
#endif
#if defined(DISPLAY_V1_1)
  // No partial-window support on this controller: always the whole frame.
  const uint16_t length = BaseDisplay::panel_height * BaseDisplay::panel_width / 8;
#else
  const uint16_t length = pagefile_length;
#endif
  if (fastmode_state == OFF) {
    sendBuffer(kNewRam, page_black, length);
    sendBuffer(kOldRam, page_black, length);
  } else {
    sendBuffer(fastmode_secondpass ? kOldRam : kNewRam, page_black, length);
  }
#if PALA_DIAGNOSTICS
  Serial.printf("[perf] panel tx_us=%lu bytes=%u\n", (unsigned long)(micros() - started),
                unsigned(fastmode_state == OFF ? 2 * length : length));
#endif
#if defined(DISPLAY_V1_1)
  while (digitalRead(pin_busy) == LOW)  // busy is active-low on this controller
    yield();
#endif
}

void PalaEInkDisplay::PanelAccess::sendBlankImageData() {
  const uint8_t blank = (default_color & WHITE) ? 0xFF : 0x00;
  const uint16_t length = BaseDisplay::panel_height * BaseDisplay::panel_width / 8;
  sendFill(kNewRam, blank, length);
  if (fastmode_state == OFF || fastmode_state == NOT_SET)
    sendFill(kOldRam, blank, length);
#if defined(DISPLAY_V1_1)
  while (digitalRead(pin_busy) == LOW)
    yield();
#endif
}

void PalaEInkDisplay::drawGray4(const uint8_t *ramNew, const uint8_t *ramOld) {
#if !defined(DISPLAY_V1_1)
  const bool prevDark = darkBorder_;
  panel_.invalidateModeState();
  setDarkBorder(false);
  fastmodeOff();
  clear();

  panel_.writeDualRam(ramNew, ramOld, Grayscale4::kPanelRamBytes);

  const uint8_t border = 0x80u;
  panel_.rawCommand(0x3C, &border, 1);

  uint8_t lut[Grayscale4::kLutBytes];
  Grayscale4::fillTunedLut(lut);
  panel_.rawCommand(0x32, lut, sizeof(lut));

  const uint8_t mode = 0xC7u;
  panel_.rawCommand(0x22, &mode, 1);
  panel_.rawCommand(0x20, nullptr, 0);
  panel_.rawWait(5000);

  panel_.invalidateModeState();
  setDarkBorder(prevDark);
#else
  (void)ramNew;
  (void)ramOld;
#endif
}

void PalaEInkDisplay::PanelAccess::rawCommand(uint8_t cmd, const uint8_t *data, size_t len) {
  begin();
  sendCommand(cmd);
  for (size_t i = 0; i < len; ++i) {
    sendData(data[i]);
  }
}

bool PalaEInkDisplay::PanelAccess::rawWait(uint32_t timeoutMs) {
  const uint32_t start = millis();
  while (rawBusy()) {
    if (static_cast<uint32_t>(millis() - start) >= timeoutMs) {
      return false;
    }
    yield();
  }
  return true;
}

void PalaEInkDisplay::PanelAccess::writeDualRam(const uint8_t *ramNew, const uint8_t *ramOld,
                                                uint16_t len) {
  begin();
#if !defined(DISPLAY_V1_1)
  // Full panel RAM window: 128px (16 bytes) x 250 lines = 4000 bytes.
  sendCommand(0x11);
  sendData(0x03);
  sendCommand(0x44);
  sendData(0x00);
  sendData(0x0F);
  sendCommand(0x45);
  sendData(0x00);
  sendData(0xF9);
  sendCommand(0x4E);
  sendData(0x00);
  sendCommand(0x4F);
  sendData(0x00);
  sendBuffer(kNewRam, ramNew, len);

  sendCommand(0x4E);
  sendData(0x00);
  sendCommand(0x4F);
  sendData(0x00);
  sendBuffer(kOldRam, ramOld, len);
#else
  sendBuffer(kNewRam, ramNew, len);
  sendBuffer(kOldRam, ramOld, len);
#endif
}
#endif  // !PALA_SIM
