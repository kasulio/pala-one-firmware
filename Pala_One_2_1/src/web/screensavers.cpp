#include "src/web/screensavers.h"

#include <WiFi.h> // WiFiClient

#include "src/config.h"
#include "src/state.h"
#include "src/ui/screensavers.h"
#include "src/web/api.h"

// ============================================================================
//  Screensaver editor + slot manager — WebUI side.
//
//  The actual rotation logic lives in src/ui/screensavers.{h,cpp}; this file
//  is purely HTTP glue: it renders the editor page, accepts multipart
//  uploads, serves slot thumbnails (as BMP so any browser can render them),
//  and accepts mode + delete commands.
// ============================================================================

namespace {

// Per-session upload state. `slotTarget == -1` and `legacy == true` means
// the upload is destined for /sleep.bin (legacy single image); otherwise
// it goes into a Screensavers slot.
struct SlotUpload {
  File tmpFile;
  String tmpPath;
  int slotTarget = -1;
  bool legacy = false;
  bool ok = false;
  String error;
};

struct PreviewUpload {
  uint8_t buf[Screensavers::SCREENSAVER_GRAY_BYTES];
  size_t len = 0;
  bool overflow = false;
  bool ok = false;
  String error;
};

SlotUpload s_up;
PreviewUpload s_preview;

} // namespace

void resetScreensaverUpload() {
  if (s_up.tmpFile)
    s_up.tmpFile.close();
  s_up = SlotUpload{};
  s_preview.len = 0;
  s_preview.overflow = false;
  s_preview.ok = false;
  s_preview.error = "";
}

// Reverse the bit order of one byte. The XBM/XBitmap format is LSB-first;
// BMP's monochrome row data is MSB-first. One reverse per byte at thumbnail
// generation time is plenty cheap for 3904 bytes.
static uint8_t reverseBits8(uint8_t b) {
  b = (uint8_t)(((b & 0xF0) >> 4) | ((b & 0x0F) << 4));
  b = (uint8_t)(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
  b = (uint8_t)(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
  return b;
}

// ============================================================================
//  GET /screensavers/thumb — render the requested image as a 250x122 BMP.
//  1-bit (3904 B) serves a 1-bit BMP; 4-gray (7808 B) serves a 4-bit BMP with
//  a 4-shade e-ink palette.
// ============================================================================
static void handleSleepThumb() {
  markWebActivity();
  static uint8_t buf[Screensavers::SCREENSAVER_GRAY_BYTES];
  size_t len = 0;

  if (server.hasArg("single")) {
    len = Screensavers::readSingle(buf);
  } else if (server.hasArg("slot")) {
    int slot = server.arg("slot").toInt();
    len = Screensavers::readSlot(slot, buf);
  }

  if (len == 0) {
    server.send(404, "text/plain; charset=utf-8", D_WEB_SS_ERR_THUMB_NOT_FOUND);
    return;
  }

  server.sendHeader("Cache-Control",
                    server.hasArg("v") ? "public, max-age=3600" : "no-cache");
  if (server.hasArg("download"))
    server.sendHeader("Content-Disposition", "attachment; filename=\"screensaver.bmp\"");

  if (len == static_cast<size_t>(Screensavers::SCREENSAVER_GRAY_BYTES)) {
    // 4-bit BMP: 14-byte file header + 40-byte info header + 16-byte palette (4 colors).
    // Row stride: ceil(250 / 2) = 125 bytes, padded to 4-byte boundary -> 128 bytes/row.
    const int rowBytes = 128;
    const int bmpHdr = 14 + 40 + 16;
    const int imgBytes = rowBytes * SCREEN_H;
    const int total = bmpHdr + imgBytes;

    uint8_t hdr[bmpHdr] = {
        0x42, 0x4D,
        (uint8_t)(total & 0xFF), (uint8_t)((total >> 8) & 0xFF),
        (uint8_t)((total >> 16) & 0xFF), (uint8_t)((total >> 24) & 0xFF),
        0, 0, 0, 0,
        (uint8_t)(bmpHdr & 0xFF), (uint8_t)((bmpHdr >> 8) & 0xFF),
        (uint8_t)((bmpHdr >> 16) & 0xFF), (uint8_t)((bmpHdr >> 24) & 0xFF),
        40, 0, 0, 0,
        (uint8_t)(SCREEN_W & 0xFF), (uint8_t)((SCREEN_W >> 8) & 0xFF), 0, 0,
        (uint8_t)(SCREEN_H & 0xFF), (uint8_t)((SCREEN_H >> 8) & 0xFF), 0, 0,
        1, 0,
        4, 0,
        0, 0, 0, 0,
        (uint8_t)(imgBytes & 0xFF), (uint8_t)((imgBytes >> 8) & 0xFF),
        (uint8_t)((imgBytes >> 16) & 0xFF), (uint8_t)((imgBytes >> 24) & 0xFF),
        0x13, 0x0B, 0, 0,
        0x13, 0x0B, 0, 0,
        4, 0, 0, 0,
        0, 0, 0, 0,
        // Palette (B, G, R, 0): 0=Black, 1=Dark Gray, 2=Light Gray, 3=White
        23, 26, 27, 0,
        102, 100, 96, 0,
        174, 172, 168, 0,
        237, 244, 247, 0,
    };

    server.setContentLength(total);
    server.send(200, "image/bmp", "");
    WiFiClient client = server.client();
    client.write(hdr, sizeof(hdr));

    const uint8_t *planeMsb = buf;
    const uint8_t *planeLsb = buf + Screensavers::SCREENSAVER_BYTES;
    uint8_t rowOut[rowBytes];
    for (int y = SCREEN_H - 1; y >= 0; --y) {
      memset(rowOut, 0, sizeof(rowOut));
      const int srcRow = y * 32;
      for (int x = 0; x < SCREEN_W; x += 2) {
        const int b0 = srcRow + (x >> 3);
        const uint8_t m0 = static_cast<uint8_t>(1u << (x & 7));
        const uint8_t p0 = static_cast<uint8_t>(((planeMsb[b0] & m0) ? 2u : 0u) |
                                                ((planeLsb[b0] & m0) ? 1u : 0u));
        const int x1 = x + 1;
        const int b1 = srcRow + (x1 >> 3);
        const uint8_t m1 = static_cast<uint8_t>(1u << (x1 & 7));
        const uint8_t p1 = static_cast<uint8_t>(((planeMsb[b1] & m1) ? 2u : 0u) |
                                                ((planeLsb[b1] & m1) ? 1u : 0u));
        rowOut[x >> 1] = static_cast<uint8_t>((p0 << 4) | p1);
      }
      client.write(rowOut, sizeof(rowOut));
    }
    return;
  }

  // Minimal 1-bit BMP — 14-byte file header, 40-byte info header, 8-byte
  // 2-color palette, then bottom-up row data (32 bytes per row, MSB-first).
  const int rowBytes = 32;
  const int bmpHdr = 14 + 40 + 8;
  const int imgBytes = rowBytes * SCREEN_H;
  const int total = bmpHdr + imgBytes;

  uint8_t hdr[bmpHdr] = {
      0x42,
      0x4D,
      (uint8_t)(total & 0xFF),
      (uint8_t)((total >> 8) & 0xFF),
      (uint8_t)((total >> 16) & 0xFF),
      (uint8_t)((total >> 24) & 0xFF),
      0,
      0,
      0,
      0,
      (uint8_t)(bmpHdr & 0xFF),
      (uint8_t)((bmpHdr >> 8) & 0xFF),
      (uint8_t)((bmpHdr >> 16) & 0xFF),
      (uint8_t)((bmpHdr >> 24) & 0xFF),
      40,
      0,
      0,
      0,
      (uint8_t)(SCREEN_W & 0xFF),
      (uint8_t)((SCREEN_W >> 8) & 0xFF),
      0,
      0,
      (uint8_t)(SCREEN_H & 0xFF),
      (uint8_t)((SCREEN_H >> 8) & 0xFF),
      0,
      0,
      1,
      0,
      1,
      0,
      0,
      0,
      0,
      0,
      (uint8_t)(imgBytes & 0xFF),
      (uint8_t)((imgBytes >> 8) & 0xFF),
      (uint8_t)((imgBytes >> 16) & 0xFF),
      (uint8_t)((imgBytes >> 24) & 0xFF),
      0x13,
      0x0B,
      0,
      0,
      0x13,
      0x0B,
      0,
      0,
      2,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      // BMP palette: index 0 = black, index 1 = white. The eink panel draws
      // 1 = white pixel, so flip the palette so the preview matches.
      0,
      0,
      0,
      0,
      255,
      255,
      255,
      0,
  };

  // Flip rows bottom-up and reverse bit order in place so the whole BMP goes
  // out in two writes instead of 125 separate TCP packets.
  for (int top = 0, bot = SCREEN_H - 1; top <= bot; ++top, --bot) {
    uint8_t *rTop = &buf[top * rowBytes];
    uint8_t *rBot = &buf[bot * rowBytes];
    if (top == bot) {
      for (int i = 0; i < rowBytes; ++i)
        rTop[i] = reverseBits8(rTop[i]);
    } else {
      for (int i = 0; i < rowBytes; ++i) {
        const uint8_t a = reverseBits8(rTop[i]);
        rTop[i] = reverseBits8(rBot[i]);
        rBot[i] = a;
      }
    }
  }

  server.setContentLength(total);
  server.send(200, "image/bmp", "");
  WiFiClient client = server.client();
  client.write(hdr, sizeof(hdr));
  client.write(buf, imgBytes);
}

// ============================================================================
//  GET /screensavers/download — serve raw 3904B (1-bit) or 7808B (4-gray) .bin.
// ============================================================================
static void handleSleepDownload() {
  markWebActivity();
  static uint8_t buf[Screensavers::SCREENSAVER_GRAY_BYTES];
  size_t len = 0;
  String filename = "screensaver.bin";

  if (server.hasArg("single")) {
    len = Screensavers::readSingle(buf);
    filename = "sleep.bin";
  } else if (server.hasArg("slot")) {
    int slot = server.arg("slot").toInt();
    if (slot >= 0 && slot < Screensavers::MAX_SLOTS) {
      len = Screensavers::readSlot(slot, buf);
      filename = "screensaver-slot-" + String(slot) + ".bin";
    }
  }

  if (len == 0) {
    server.send(404, "text/plain; charset=utf-8", D_WEB_SS_ERR_NOT_FOUND);
    return;
  }

  server.setContentLength(len);
  server.sendHeader("Content-Disposition", String("attachment; filename=\"") + filename + "\"");
  server.send(200, "application/octet-stream", "");
  WiFiClient client = server.client();
  client.write(buf, len);
}

// ============================================================================
//  POST /api/screensavers/upload — multipart upload to a specific slot or to
//  the legacy /sleep.bin. Streaming, atomic via .tmp rename.
// ============================================================================

static void handleScreensaverUploadStream() {
  markWebActivity();
  HTTPUpload &up = server.upload();

  if (up.status == UPLOAD_FILE_START) {
    s_up = SlotUpload{};
    s_up.legacy = server.hasArg("single");
    if (!s_up.legacy) {
      // No slot arg → auto-pick first free.
      int requested = -1;
      if (server.hasArg("slot"))
        requested = server.arg("slot").toInt();
      if (requested < 0 || requested >= Screensavers::MAX_SLOTS) {
        requested = Screensavers::firstFreeSlot();
      }
      if (requested < 0) {
        s_up.error = D_WEB_SS_ERR_SLOTS_FULL;
        return;
      }
      s_up.slotTarget = requested;
      s_up.tmpPath = "/screensavers/upload.tmp";
    } else {
      s_up.tmpPath = "/sleep.bin.tmp";
    }
    if (FS.exists(s_up.tmpPath))
      FS.remove(s_up.tmpPath);
    s_up.tmpFile = FS.open(s_up.tmpPath, "w");
    if (!s_up.tmpFile)
      s_up.error = D_WEB_SS_ERR_CANT_CREATE_TMP;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_up.error.length() > 0)
      return;
    if (s_up.tmpFile && up.currentSize > 0) {
      if (s_up.tmpFile.size() + up.currentSize > 8192) {
        s_up.tmpFile.close();
        if (FS.exists(s_up.tmpPath))
          FS.remove(s_up.tmpPath);
        s_up.error = D_WEB_SS_ERR_IMAGE_TOO_LARGE;
        return;
      }
      size_t wrote = s_up.tmpFile.write(up.buf, up.currentSize);
      if (wrote != up.currentSize) {
        s_up.tmpFile.close();
        if (FS.exists(s_up.tmpPath))
          FS.remove(s_up.tmpPath);
        s_up.error = D_WEB_ERR_WRITE_FAILED;
        return;
      }
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (s_up.tmpFile)
      s_up.tmpFile.close();
    File f = FS.open(s_up.tmpPath, "r");
    size_t sz = f ? f.size() : 0;
    if (f)
      f.close();

    if (!Screensavers::isValidSize(sz)) {
      if (FS.exists(s_up.tmpPath))
        FS.remove(s_up.tmpPath);
      if (sz == 0) {
        s_up.error = D_WEB_SS_ERR_CHOOSE_IMAGE;
      } else {
        char msg[80];
        snprintf(msg, sizeof(msg), D_WEB_SS_ERR_EXACT_BYTES_FMT, Screensavers::SCREENSAVER_BYTES);
        s_up.error = msg;
      }
      s_up.ok = false;
    } else if (s_up.legacy) {
      if (FS.exists("/sleep.bin"))
        FS.remove("/sleep.bin");
      if (FS.rename(s_up.tmpPath, "/sleep.bin")) {
        s_up.ok = true;
      } else {
        if (FS.exists(s_up.tmpPath))
          FS.remove(s_up.tmpPath);
        s_up.error = D_WEB_SS_ERR_SAVE_SLEEP;
      }
    } else {
      if (Screensavers::installFromTemp(s_up.slotTarget, s_up.tmpPath)) {
        s_up.ok = true;
      } else {
        s_up.error = D_WEB_SS_ERR_SAVE_SLOT;
      }
    }
    s_up.tmpPath = "";
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (s_up.tmpFile)
      s_up.tmpFile.close();
    if (s_up.tmpPath.length() > 0 && FS.exists(s_up.tmpPath))
      FS.remove(s_up.tmpPath);
    s_up.tmpPath = "";
    s_up.ok = false;
    s_up.error = D_WEB_ERR_UPLOAD_ABORTED;
  }
}

// ============================================================================
//  JSON API for the single-page app. Thumbnails and raw downloads reuse
//  /screensavers/thumb and /screensavers/download.
// ============================================================================
static const char *modeName(Screensavers::Mode m) {
  return m == Screensavers::Mode::Cycle     ? "cycle"
         : m == Screensavers::Mode::Shuffle ? "shuffle"
                                            : "single";
}

static void handleApiList() {
  JsonDocument doc;
  doc["ok"] = true;
  doc["mode"] = modeName(Screensavers::currentMode());
  doc["width"] = SCREEN_W;
  doc["height"] = SCREEN_H;
  doc["bytes"] = Screensavers::SCREENSAVER_BYTES;
  doc["maxSlots"] = Screensavers::MAX_SLOTS;
  doc["nextFree"] = Screensavers::firstFreeSlot();
  doc["single"] = FS.exists("/sleep.bin");
  JsonArray slots = doc["slots"].to<JsonArray>();
  for (int i = 0; i < Screensavers::MAX_SLOTS; i++) {
    JsonObject slot = slots.add<JsonObject>();
    slot["slot"] = i;
    slot["populated"] = Screensavers::slotExists(i);
  }
  sendJson(200, doc);
}

static void handleApiUploadDone() {
  if (!s_up.ok) {
    sendJsonError(400, s_up.error.length() ? s_up.error : String(D_WEB_SS_ERR_UPLOAD_FAILED));
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  if (s_up.legacy)
    doc["single"] = true;
  else
    doc["slot"] = s_up.slotTarget;
  sendJson(200, doc);
}

// Copies a slot over the single image so Single mode shows it.
static bool copySlotToSingle(int slot) {
  static uint8_t buf[Screensavers::SCREENSAVER_GRAY_BYTES];
  const size_t len = Screensavers::readSlot(slot, buf);
  if (len == 0)
    return false;
  const char *tmp = "/sleep.bin.tmp";
  File f = FS.open(tmp, "w");
  if (!f)
    return false;
  const bool wrote = f.write(buf, len) == len;
  f.close();
  if (!wrote) {
    FS.remove(tmp);
    return false;
  }
  if (FS.exists("/sleep.bin"))
    FS.remove("/sleep.bin");
  return FS.rename(tmp, "/sleep.bin");
}

// ============================================================================
//  POST /api/screensavers/preview — show an existing slot or /sleep.bin on
//  the device display right now (while staying in Upload mode).
// ============================================================================
static void handleApiPreview() {
  markWebActivity();
  JsonDocument body;
  if (!readJsonBody(body))
    return;

  bool ok = false;
  if (body["single"].is<bool>() && body["single"].as<bool>()) {
    ok = Screensavers::previewSingle();
  } else if (body["slot"].is<int>()) {
    ok = Screensavers::previewSlot(body["slot"].as<int>());
  } else {
    sendJsonError(400, D_WEB_SS_ERR_NOT_FOUND, "missing_slot");
    return;
  }

  if (!ok) {
    sendJsonError(404, D_WEB_SS_ERR_NOT_FOUND);
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(200, doc);
}

// ============================================================================
//  POST /api/screensavers/preview-upload — stream a raw 3904B (1-bit) or
//  7808B (4-gray) bitmap from the editor directly to RAM and show it on the
//  device without writing to flash.
// ============================================================================
static void handlePreviewUploadStream() {
  markWebActivity();
  const HTTPUpload &up = server.upload();

  if (up.status == UPLOAD_FILE_START) {
    s_preview.len = 0;
    s_preview.overflow = false;
    s_preview.ok = false;
    s_preview.error = "";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_preview.overflow)
      return;
    if (s_preview.len + up.currentSize > sizeof(s_preview.buf)) {
      s_preview.overflow = true;
      s_preview.error = D_WEB_SS_ERR_IMAGE_TOO_LARGE;
      return;
    }
    memcpy(s_preview.buf + s_preview.len, up.buf, up.currentSize);
    s_preview.len += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END) {
    if (s_preview.overflow) {
      s_preview.ok = false;
    } else if (!Screensavers::isValidSize(s_preview.len)) {
      s_preview.ok = false;
      s_preview.error = D_WEB_SS_ERR_CHOOSE_IMAGE;
    } else {
      s_preview.ok = Screensavers::previewBuffer(s_preview.buf, s_preview.len);
      if (!s_preview.ok)
        s_preview.error = D_WEB_SS_ERR_UPLOAD_FAILED;
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    s_preview.len = 0;
    s_preview.ok = false;
    s_preview.error = D_WEB_ERR_UPLOAD_ABORTED;
  }
}

static void handleApiPreviewUploadDone() {
  if (!s_preview.ok) {
    sendJsonError(400, s_preview.error.length() ? s_preview.error : String(D_WEB_SS_ERR_UPLOAD_FAILED));
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(200, doc);
}

static void handleApiSelect() {
  JsonDocument body;
  if (!readJsonBody(body))
    return;
  const String mode = body["mode"] | "";
  if (mode.length() && mode != "single" && mode != "cycle" && mode != "shuffle") {
    sendJsonError(400, D_WEB_SETTINGS_INVALID, "mode_invalid");
    return;
  }
  if (body["slot"].is<int>()) {
    const int slot = body["slot"].as<int>();
    if (!Screensavers::slotExists(slot)) {
      sendJsonError(404, D_WEB_SS_ERR_NOT_FOUND);
      return;
    }
    if (!copySlotToSingle(slot)) {
      sendJsonError(500, D_WEB_SS_ERR_SAVE_SLEEP);
      return;
    }
    if (!mode.length())
      Screensavers::setMode(Screensavers::Mode::Single);
  }
  if (mode == "cycle")
    Screensavers::setMode(Screensavers::Mode::Cycle);
  else if (mode == "shuffle")
    Screensavers::setMode(Screensavers::Mode::Shuffle);
  else if (mode == "single")
    Screensavers::setMode(Screensavers::Mode::Single);
  handleApiList();
}

static void handleApiDelete() {
  JsonDocument body;
  if (!readJsonBody(body))
    return;
  if (body["single"].is<bool>() && body["single"].as<bool>()) {
    if (FS.exists("/sleep.bin"))
      FS.remove("/sleep.bin");
  } else if (body["slot"].is<int>()) {
    Screensavers::deleteSlot(body["slot"].as<int>());
  } else {
    sendJsonError(400, D_WEB_SS_ERR_NOT_FOUND, "missing_slot");
    return;
  }
  handleApiList();
}

// ============================================================================
//  Route registration.
// ============================================================================
void registerScreensaverRoutes() {
  server.on("/screensavers/thumb", HTTP_GET, handleSleepThumb);
  server.on("/screensavers/download", HTTP_GET, handleSleepDownload);
  server.on("/api/screensavers", HTTP_GET, handleApiList);
  server.on("/api/screensavers/upload", HTTP_POST, handleApiUploadDone,
            handleScreensaverUploadStream);
  server.on("/api/screensavers/preview", HTTP_POST, handleApiPreview);
  server.on("/api/screensavers/preview-upload", HTTP_POST, handleApiPreviewUploadDone,
            handlePreviewUploadStream);
  server.on("/api/screensavers/select", HTTP_POST, handleApiSelect);
  server.on("/api/screensavers/delete", HTTP_POST, handleApiDelete);
}
