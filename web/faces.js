// Faces as the game draws them, from the player's own FACES.PIC and FACESF.PIC (nothing of the game's art is
// part of this site): the PIC decoder of src/formats/lzw.c, the sprites FINAL cuts in 1100:7E77, the face of
// 1100:7AFE, the file photo of 1100:7C67, the MasterMind portrait of 1100:1214 and GAME's watch-the-building
// view of 10F7:23C9 (as drawn with animations off).
(function (root, factory) {
  if (typeof module === 'object') module.exports = factory();
  else root.CVFaces = factory();
})(this, function () {
  'use strict';

  // MGRAPHIC.EXE's 16 colours with the game's default palette block, which shows colour 5 as black.
  const PALETTE = [[0, 0, 0], [0, 0, 170], [0, 170, 0], [0, 170, 170], [170, 0, 0], [0, 0, 0], [170, 85, 0],
    [170, 170, 170], [85, 85, 85], [85, 85, 255], [85, 255, 85], [85, 255, 255], [255, 85, 85], [255, 85, 255],
    [255, 255, 85], [255, 255, 255]];
  const CLEAR = 255;                         // a pixel nothing was drawn on

  // ---------------------------------------------------------------- PIC files (formats 0x07 and 0x0F)
  function decodePIC(src) {
    src = Uint8Array.from(src);
    const rd16 = o => src[o] | (src[o + 1] << 8);
    const fmt = rd16(0), w = rd16(2), h = rd16(4);
    if (fmt !== 0x07 && fmt !== 0x0F) throw new Error('not a PIC image (format 0x' + fmt.toString(16) + ')');
    if (!(w > 0 && h > 0 && w <= 4096 && h <= 4096)) throw new Error('bad PIC size ' + w + 'x' + h);
    let p = fmt === 0x0F ? 22 : 6;
    const maxbits = Math.min(src[p++], 12);
    let pos = p, bitbuf = 0, bitcnt = 0, width = 9, mask = 0x1FF, next = 0x100, prevCode = 0, prevFirst = 0;
    const prefix = new Uint16Array(4096), suffix = new Uint8Array(4096), stack = [];
    const reset = () => { width = 9; mask = 0x1FF; next = 0x100; prevCode = 0; prevFirst = 0; };
    const readCode = () => {
      while (bitcnt < width) {
        if (pos >= src.length) return -1;
        bitbuf += src[pos++] * 2 ** bitcnt;
        bitcnt += 8;
      }
      const code = bitbuf % 2 ** width;
      bitbuf = Math.floor(bitbuf / 2 ** width);
      bitcnt -= width;
      return code;
    };
    const lzwByte = () => {
      if (stack.length) return stack.pop();
      let code = readCode(), walk;
      if (code < 0) return -1;
      if (code >= next) { code = next; stack.push(prevFirst); walk = prevCode; } else walk = code;
      while (walk >= 0x100 && stack.length < 4199) { stack.push(suffix[walk]); walk = prefix[walk]; }
      stack.push(walk);
      const first = stack[stack.length - 1];
      prevFirst = first;
      if (next < 4096) { prefix[next] = prevCode; suffix[next] = first; }   // (entry 0x100 is junk, as in the original)
      prevCode = code;
      if (next >= mask) { width++; mask = mask * 2 + 1; }
      next++;
      if (width > maxbits) reset();
      return stack.pop();
    };
    let rleLast = 0, rleLeft = 0;
    const rleByte = () => {
      for (;;) {
        if (rleLeft > 0) { rleLeft--; return rleLast; }
        const b = lzwByte();
        if (b < 0) return -1;
        if (b !== 0x90) { rleLast = b; return b; }
        const n = lzwByte();
        if (n < 0) return -1;
        if (n === 0) { rleLast = 0x90; return 0x90; }
        if (n < 2) continue;                 // "aa 90 01": nothing more
        rleLeft = n - 2;
        return rleLast;
      }
    };
    const px = new Uint8Array(w * h);
    for (let y = 0; y < h; y++) {
      const stride = y < h - 1 && w & 1 ? w + 1 : w;
      for (let x = 0; x < stride; x += 2) {
        const b = rleByte();
        if (b < 0) throw new Error('the PIC file ends early');
        if (x < w) px[y * w + x] = b & 0x0F;
        if (x + 1 < w) px[y * w + x + 1] = b >> 4;
      }
    }
    return { w, h, px };
  }

  // ---------------------------------------------------------------- the sprites FINAL cuts (DS:9E9C + 2i)
  // 0-27h: FACESF.PIC's face parts, 28h-4Fh: FACES.PIC's (8 columns x 5 rows: hair, eyes, nose, mouth, heads),
  // 68h-6Bh: FACES.PIC's clothes, 70h-73h: FACESF.PIC's.
  class Sheets {
    constructor(faces, facesf) {
      this.faces = decodePIC(faces);
      this.facesf = decodePIC(facesf);
      for (const s of [this.faces, this.facesf])
        if (s.w !== 320 || s.h !== 200) throw new Error('a FACES picture is 320 x 200');
      this.cache = new Map();
    }
    sprite(i) {
      if (this.cache.has(i)) return this.cache.get(i);
      let sheet, x, y, w, h;
      if (i < 0x50) {
        sheet = i < 0x28 ? this.facesf : this.faces;
        const k = i % 0x28;
        [x, y, w, h] = [(k % 8) * 32 + 1, Math.floor(k / 8) * 0x23 + 1, 0x1E, 0x21];
      } else if (i >= 0x68 && i < 0x6C || i >= 0x70 && i < 0x74) {
        sheet = i < 0x70 ? this.faces : this.facesf;
        [x, y, w, h] = [0x101, 0x14 * (i & 3), 0x2C, 0x12];
      } else throw new Error('no sprite ' + i);
      const px = new Uint8Array(w * h);
      for (let r = 0; r < h; r++) px.set(sheet.px.subarray((y + r) * 320 + x, (y + r) * 320 + x + w), r * w);
      const s = { w, h, px };
      this.cache.set(i, s);
      return s;
    }
  }

  // A piece of the screen: draws in the game's coordinates, keeps (x0, y0, w, h) of them.
  class Canvas {
    constructor(x0, y0, w, h) {
      Object.assign(this, { x0, y0, w, h });
      this.px = new Uint8Array(w * h).fill(CLEAR);
    }
    fill(x, y, w, h, c) {
      for (let r = y; r < y + h; r++) for (let k = x; k < x + w; k++) this.put(k, r, c);
    }
    put(x, y, c) {
      x -= this.x0; y -= this.y0;
      if (x >= 0 && y >= 0 && x < this.w && y < this.h) this.px[y * this.w + x] = c;
    }
    sprite(s, x, y) {                        // colour 0 is transparent (MGRAPHIC's sprite draw)
      for (let r = 0; r < s.h; r++)
        for (let k = 0; k < s.w; k++) { const c = s.px[r * s.w + k]; if (c) this.put(x + k, y + r, c); }
    }
    recolor(x, y, w, h, from, to) {
      for (let r = y; r < y + h; r++)
        for (let k = x; k < x + w; k++) {
          const xx = k - this.x0, yy = r - this.y0;
          if (xx >= 0 && yy >= 0 && xx < this.w && yy < this.h && this.px[yy * this.w + xx] === from) this.px[yy * this.w + xx] = to;
        }
    }
  }

  // 1100:7AFE: head, mouth, nose, eyes, hair, then the hair colour (and the skin, for colouring 3)
  function face(cv, sh, bits, x, y) {
    const base = bits & 1 ? 0x28 : 0;
    for (const i of [(bits & 2) * 2 + 0x20, ((bits >> 4) & 7) + 0x18, ((bits >> 7) & 7) + 0x10, ((bits >> 10) & 7) + 8,
      (bits >> 13) & 7]) cv.sprite(sh.sprite(i + base), x + 1, y + 1);
    switch ((bits >> 2) & 3) {
      case 0: cv.recolor(x, y, 0x20, 0x23, 0xB, 0xE); break;
      case 1: cv.recolor(x, y, 0x20, 0x23, 0xB, 6); break;
      case 3: cv.recolor(x, y, 0x20, 0x23, 0xC, 6); // falls through
      case 2: cv.recolor(x, y, 0x20, 0x23, 0xB, 5); break;
    }
  }

  // The views. Each returns {w, h, px} of colour indices (CLEAR where nothing is drawn).
  function render(sh, view, bits, clothes) {
    bits &= 0xFFFF;
    let cv;
    if (view === 'photo' || view === 'portrait') {
      const x = 2, y = 2;
      cv = new Canvas(0, 0, 0x36, 0x38);
      const back = ((bits >> 2) & 3) === 3 ? 7 : 3;
      if (view === 'photo') {                // 1100:7C67: a file photo, grey but for the clothes
        cv.fill(x - 2, y - 2, 0x36, 0x38, 7);
        cv.fill(x - 1, y - 1, 0x34, 0x36, 0xF);
        cv.fill(x + 2, y + 2, 0x2E, 0x2D, 0);
        cv.fill(x + 3, y + 3, 0x2C, 0x2B, back);
        face(cv, sh, bits, x + 0xD, y + 3);
        for (const [a, b] of [[8, 5], [0xC, 7], [0xE, 0xF], [6, 8], [4, 8], [1, 8], [10, 7], [9, 7]]) cv.recolor(x, y, 0x32, 0x32, a, b);
        cv.sprite(sh.sprite((bits & 1 ? 0x68 : 0x70) + (bits & 3)), x + 3, y + 0x1C);
      } else {                               // 1100:1214: a MasterMind's portrait, in colour
        cv.fill(x - 2, y - 2, 0x36, 0x38, 7);
        cv.fill(x - 1, y - 1, 0x34, 0x36, 0xD);
        cv.fill(x + 2, y + 2, 0x2E, 0x2D, 5);
        cv.fill(x + 3, y + 3, 0x2C, 0x2B, back);
        face(cv, sh, bits, x + 0xC, y + 3);
        cv.sprite(sh.sprite((bits & 1 ? 0x68 : 0x70) + (clothes & 3)), x + 3, y + 0x1C);
      }
    } else if (view === 'watch') {           // 10F7:23C9 with animations off: someone leaving the building
      cv = new Canvas(0xD0, 0x1A, 0x38, 0x38);  // the part of the window (0xA8, 8, 0x90 x 0x60) around the person
      cv.fill(0xA8, 8, 0x90, 0x60, 1);
      face(cv, sh, bits, 0xE0, 0x20);
      cv.sprite(sh.sprite((bits & 3) + 0x68), 0xD6, 0x39);
    } else {                                 // the face alone
      cv = new Canvas(0, 0, 0x20, 0x23);
      face(cv, sh, bits, 0, 0);
    }
    return { w: cv.w, h: cv.h, px: cv.px };
  }

  function toRGBA(img, scale = 1) {
    const W = img.w * scale, H = img.h * scale, out = new Uint8ClampedArray(W * H * 4);
    for (let y = 0; y < H; y++)
      for (let x = 0; x < W; x++) {
        const c = img.px[Math.floor(y / scale) * img.w + Math.floor(x / scale)], o = (y * W + x) * 4;
        if (c === CLEAR) continue;
        [out[o], out[o + 1], out[o + 2]] = PALETTE[c];
        out[o + 3] = 255;
      }
    return { w: W, h: H, data: out };
  }

  return { PALETTE, CLEAR, decodePIC, Sheets, render, toRGBA };
});
