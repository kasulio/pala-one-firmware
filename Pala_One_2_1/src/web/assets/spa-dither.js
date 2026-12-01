// Screensaver bitmaps: 250x122, 1 bit per pixel, rows of 32 bytes, LSB
// first, bit set = white. The layout src/ui/screensavers.cpp hands to
// drawXBitmap and /screensavers/thumb converts to BMP.
(function (G) {
  'use strict';
  var P = G.Pala || (G.Pala = {});
  var W = 250, H = 122, ROW = 32, BYTES = ROW * H, GRAY_BYTES = BYTES * 2;
  // Calibrated reflectance of the 4-level LUT (0=Black, 1=Dark, 2=Light, 3=White).
  var GRAY4_PAL = [0, 80, 170, 255];
  var GRAY4_RGB = [[27, 26, 23], [96, 100, 102], [168, 172, 174], [247, 244, 237]];

  // Luma of RGBA pixels composited on white, with brightness (-100..100)
  // and contrast (-100..100) applied around mid-grey.
  function grey(rgba, options) {
    options = options || {};
    var brightness = (options.brightness || 0) * 2.55;
    var c = Math.max(-99, Math.min(100, options.contrast || 0)) * 2.55;
    var factor = (259 * (c + 255)) / (255 * (259 - c));
    var out = new Float32Array(rgba.length / 4);
    for (var i = 0, p = 0; p < out.length; i += 4, p++) {
      var a = rgba[i + 3] / 255;
      var l = (rgba[i] * 299 + rgba[i + 1] * 587 + rgba[i + 2] * 114) / 1000;
      l = l * a + 255 * (1 - a);
      out[p] = factor * (l + brightness - 128) + 128;
    }
    return out;
  }

  // Error-diffusion kernels: [dx, dy, weight] taps and their divisor.
  var DIFFUSE = {
    floyd: { div: 16, taps: [[1, 0, 7], [-1, 1, 3], [0, 1, 5], [1, 1, 1]] },
    atkinson: { div: 8, taps: [[1, 0, 1], [2, 0, 1], [-1, 1, 1], [0, 1, 1], [1, 1, 1], [0, 2, 1]] },
    jarvis: { div: 48, taps: [[1, 0, 7], [2, 0, 5], [-2, 1, 3], [-1, 1, 5], [0, 1, 7], [1, 1, 5], [2, 1, 3],
      [-2, 2, 1], [-1, 2, 3], [0, 2, 5], [1, 2, 3], [2, 2, 1]] },
    stucki: { div: 42, taps: [[1, 0, 8], [2, 0, 4], [-2, 1, 2], [-1, 1, 4], [0, 1, 8], [1, 1, 4], [2, 1, 2],
      [-2, 2, 1], [-1, 2, 2], [0, 2, 4], [1, 2, 2], [2, 2, 1]] },
    burkes: { div: 32, taps: [[1, 0, 8], [2, 0, 4], [-2, 1, 2], [-1, 1, 4], [0, 1, 8], [1, 1, 4], [2, 1, 2]] },
    sierra: { div: 32, taps: [[1, 0, 5], [2, 0, 3], [-2, 1, 2], [-1, 1, 4], [0, 1, 5], [1, 1, 4], [2, 1, 2],
      [-1, 2, 2], [0, 2, 3], [1, 2, 2]] },
    sierraLite: { div: 4, taps: [[1, 0, 2], [-1, 1, 1], [0, 1, 1]] }
  };
  function bayer(n) {
    if (n === 1) return [[0]];
    var half = bayer(n / 2), out = [];
    for (var y = 0; y < n; y++) {
      out.push([]);
      for (var x = 0; x < n; x++) {
        var v = 4 * half[y % (n / 2)][x % (n / 2)];
        out[y].push(v + [[0, 2], [3, 1]][y < n / 2 ? 0 : 1][x < n / 2 ? 0 : 1]);
      }
    }
    return out;
  }
  var ORDERED = {
    bayer2: bayer(2), bayer4: bayer(4), bayer8: bayer(8),
    halftone: [[12, 5, 6, 13], [4, 0, 1, 7], [11, 3, 2, 8], [15, 10, 9, 14]]
  };
  var METHODS = ['floyd', 'atkinson', 'jarvis', 'stucki', 'burkes', 'sierra', 'sierraLite', 'bayer2', 'bayer4', 'bayer8', 'halftone', 'threshold'];

  // 1 = white. `method` is one of METHODS; unknown names fall back to a plain
  // threshold. Ordered patterns are centred on `threshold`, so it still acts
  // as a brightness bias. `serpentine` alternates the scan direction of
  // error diffusion, which breaks up its diagonal "worm" artefacts.
  function dither(levels, method, threshold, invert, serpentine) {
    var t = threshold == null ? 128 : threshold, bits = new Uint8Array(W * H);
    var kernel = DIFFUSE[method], matrix = ORDERED[method];
    var work = kernel ? Float32Array.from(levels) : levels;
    var n = matrix ? matrix.length : 0, cells = n * n;
    for (var y = 0; y < H; y++) {
      var reverse = kernel && serpentine && (y & 1);
      for (var i = 0; i < W; i++) {
        var x = reverse ? W - 1 - i : i, p = y * W + x, old = work[p];
        var cut = matrix ? t + ((matrix[y % n][x % n] + 0.5) / cells - 0.5) * 255 : t;
        var white = old >= cut;
        bits[p] = white !== !!invert ? 1 : 0;
        if (!kernel) continue;
        var err = (old - (white ? 255 : 0)) / kernel.div;
        for (var k = 0; k < kernel.taps.length; k++) {
          var tap = kernel.taps[k], tx = x + (reverse ? -tap[0] : tap[0]), ty = y + tap[1];
          if (tx >= 0 && tx < W && ty < H) work[ty * W + tx] += err * tap[2];
        }
      }
    }
    return bits;
  }

  function pack(bits) {
    var out = new Uint8Array(BYTES);
    for (var y = 0; y < H; y++)
      for (var x = 0; x < W; x++)
        if (bits[y * W + x]) out[y * ROW + (x >> 3)] |= 1 << (x & 7);
    return out;
  }

  function unpack(bytes) {
    if (bytes.length !== BYTES) throw new RangeError('Screensaver must be ' + BYTES + ' bytes');
    var bits = new Uint8Array(W * H);
    for (var y = 0; y < H; y++)
      for (var x = 0; x < W; x++)
        bits[y * W + x] = bytes[y * ROW + (x >> 3)] >> (x & 7) & 1;
    return bits;
  }

  function toRgba(bits, ink, paper) {
    ink = ink || [27, 26, 23];
    paper = paper || [247, 244, 237];
    var out = new Uint8ClampedArray(W * H * 4);
    for (var p = 0; p < bits.length; p++) {
      var c = bits[p] ? paper : ink;
      out[p * 4] = c[0]; out[p * 4 + 1] = c[1]; out[p * 4 + 2] = c[2]; out[p * 4 + 3] = 255;
    }
    return out;
  }

  // 4-level grayscale dither: returns Uint8Array(W*H) with values 0..3
  // (0=black, 1=dark gray, 2=light gray, 3=white). `threshold` (1..254,
  // default 128) acts as a midtone bias so the existing slider stays useful.
  function ditherGray4(levels, method, threshold, invert, serpentine) {
    var bias = (threshold == null ? 128 : threshold) - 128;
    var out = new Uint8Array(W * H);
    var kernel = DIFFUSE[method], matrix = ORDERED[method];
    var work = kernel ? Float32Array.from(levels) : levels;
    var n = matrix ? matrix.length : 0, cells = n * n;
    for (var y = 0; y < H; y++) {
      var reverse = kernel && serpentine && (y & 1);
      for (var i = 0; i < W; i++) {
        var x = reverse ? W - 1 - i : i, p = y * W + x;
        var old = Math.max(0, Math.min(255, work[p] - bias));
        var lvl;
        if (matrix) {
          var t = (matrix[y % n][x % n] + 0.5) / cells - 0.5;
          lvl = Math.max(0, Math.min(3, Math.round((old / 255) * 3 + t * 0.85)));
        } else {
          var bi = 0, bd = 1e9;
          for (var k = 0; k < 4; k++) {
            var d = Math.abs(old - GRAY4_PAL[k]);
            if (d < bd) { bd = d; bi = k; }
          }
          lvl = bi;
        }
        out[p] = invert ? (3 - lvl) : lvl;
        if (!kernel) continue;
        var err = (old - GRAY4_PAL[lvl]) / kernel.div;
        for (var k2 = 0; k2 < kernel.taps.length; k2++) {
          var tap = kernel.taps[k2], tx = x + (reverse ? -tap[0] : tap[0]), ty = y + tap[1];
          if (tx >= 0 && tx < W && ty < H) work[ty * W + tx] += err * tap[2];
        }
      }
    }
    return out;
  }

  function packGray4(levels) {
    var out = new Uint8Array(GRAY_BYTES);
    for (var y = 0; y < H; y++) {
      for (var x = 0; x < W; x++) {
        var lvl = levels[y * W + x] & 3;
        var idx = y * ROW + (x >> 3), bit = 1 << (x & 7);
        if (lvl >= 2) out[idx] |= bit;
        if (lvl & 1) out[BYTES + idx] |= bit;
      }
    }
    return out;
  }

  function unpackGray4(bytes) {
    if (bytes.length !== GRAY_BYTES) throw new RangeError('4-gray screensaver must be ' + GRAY_BYTES + ' bytes');
    var levels = new Uint8Array(W * H);
    for (var y = 0; y < H; y++) {
      for (var x = 0; x < W; x++) {
        var idx = y * ROW + (x >> 3), shift = x & 7;
        var msb = (bytes[idx] >> shift) & 1;
        var lsb = (bytes[BYTES + idx] >> shift) & 1;
        levels[y * W + x] = (msb << 1) | lsb;
      }
    }
    return levels;
  }

  function toRgbaGray4(levels, palette) {
    palette = palette || GRAY4_RGB;
    var out = new Uint8ClampedArray(W * H * 4);
    for (var p = 0; p < levels.length; p++) {
      var c = palette[levels[p] & 3];
      out[p * 4] = c[0]; out[p * 4 + 1] = c[1]; out[p * 4 + 2] = c[2]; out[p * 4 + 3] = 255;
    }
    return out;
  }

  // Placement of a source image on the 250x122 canvas: 'fit' letterboxes,
  // 'fill' crops. zoom is a percentage; pan is in screen pixels; rotation
  // is a multiple of 90 degrees.
  function place(srcW, srcH, options) {
    options = options || {};
    var turn = ((options.rotate || 0) % 360 + 360) % 360, swap = turn % 180 !== 0;
    var w = swap ? srcH : srcW, h = swap ? srcW : srcH;
    var base = (options.mode === 'fill' ? Math.max : Math.min)(W / w, H / h);
    var scale = base * (options.zoom || 100) / 100;
    return {
      cx: W / 2 + (options.panX || 0), cy: H / 2 + (options.panY || 0),
      w: srcW * scale, h: srcH * scale, angle: turn * Math.PI / 180
    };
  }

  P.dither = {
    W: W, H: H, ROW: ROW, BYTES: BYTES, GRAY_BYTES: GRAY_BYTES, METHODS: METHODS,
    grey: grey, dither: dither, pack: pack, unpack: unpack, toRgba: toRgba,
    ditherGray4: ditherGray4, packGray4: packGray4, unpackGray4: unpackGray4, toRgbaGray4: toRgbaGray4,
    place: place
  };
})(typeof globalThis !== 'undefined' ? globalThis : this);
