// The saved game model of the web editor: the same as tools/cvsave.py's Save (that file is the reference;
// tests/web/model_check.js and tests/unit/cvsave_test.py check that both give the same answers). The fields
// come from format.js, which tools/cvsave.py generates.
(function (root, factory) {
  if (typeof module === 'object') module.exports = factory(require('./format.js'));
  else root.CVModel = factory(root.CVFORMAT);
})(this, function (F) {
  'use strict';

  class FormatError extends Error {}
  class ValueError extends Error {}

  const BLOCK_IN_FILE = F.BLOCK_IN_FILE, MAX_PARTICIPANTS = F.MAX_PARTICIPANTS, MAX_EVENTS = F.MAX_EVENTS;
  const CAREER_RECORD_END = F.CAREER_RECORD_END;
  const B = off => off - BLOCK_IN_FILE;
  const intKeys = o => { const m = new Map(); for (const k in o) m.set(Number(k), o[k]); return m; };
  const DIFFICULTY = intKeys(F.DIFFICULTY), LOG_TYPES = intKeys(F.LOG_TYPES), COLOURING = intKeys(F.COLOURING);
  const MONTHS = F.MONTHS, FIRST_NAMES = F.FIRST_NAMES, SURNAMES = F.SURNAMES, MASTERMINDS = F.MASTERMINDS;
  const ACTIVITY_WORDS = F.ACTIVITY_WORDS, ACTIVITY_KINDS = intKeys(F.ACTIVITY_KINDS), PRESENCE = intKeys(F.PRESENCE);
  const SINGLE = new Set(F.single);
  const hex2 = n => n.toString(16).padStart(2, '0');
  const pyfmt = (n, width) => (n < 0 ? '-' : '') + Math.abs(n).toString(16).toUpperCase().padStart(width, '0');

  // ---------------------------------------------------------------- fields
  class Part {
    constructor(d) {
      Object.assign(this, d);
      this.choices = intKeys(d.choices || {});
      this.max = 2 ** this.width - 1;
      this.mask = this.max * 2 ** this.shift;
    }
    get(v) { return Math.floor(toUnsigned(v) / 2 ** this.shift) % (this.max + 1); }
    put(v, x) {
      if (!Number.isInteger(x) || x < 0 || x > this.max) throw new ValueError(`${this.name} takes 0 to ${this.max}`);
      const u = toUnsigned(v);
      const cleared = u - this.get(u) * 2 ** this.shift;
      return fromUnsignedLike(v, cleared + x * 2 ** this.shift);
    }
  }
  // A negative value (a signed field) is worked on as its 32-bit two's complement, and stays negative.
  const toUnsigned = v => (v < 0 ? v + 2 ** 32 : v);
  const fromUnsignedLike = (v, u) => (v < 0 && u >= 2 ** 31 ? u - 2 ** 32 : u);

  class Field {
    constructor(d) {
      Object.assign(this, d);
      this.enum = intKeys(d.enum || {});
      this.parts = (d.parts || []).map(p => new Part(p));
      this.bits = d.bits || [];
      for (const g of this.bits) g.names = intKeys(g.names || {});
      if (this.kind === 'int') {
        const bits = 8 * this.size;
        [this.lo, this.hi] = this.signed ? [-(2 ** (bits - 1)), 2 ** (bits - 1) - 1] : [0, 2 ** bits - 1];
      }
    }
    get flaglike() { return this.parts.length > 0 || this.bits.length > 0; }
    read(buf) {
      const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
      if (this.kind === 'int') {
        const o = this.off;
        if (this.size === 1) return this.signed ? dv.getInt8(o) : dv.getUint8(o);
        if (this.size === 2) return this.signed ? dv.getInt16(o, true) : dv.getUint16(o, true);
        return this.signed ? dv.getInt32(o, true) : dv.getUint32(o, true);
      }
      const b = buf.slice(this.off, this.off + this.size);
      return this.kind === 'text' ? textDecode(b) : b;
    }
    write(buf, value) {
      const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
      if (this.kind === 'int') {
        if (typeof value !== 'number' || !Number.isInteger(value)) throw new ValueError(`${this.name} takes a number`);
        if (value < this.lo || value > this.hi) throw new ValueError(`${this.name} takes ${this.lo} to ${this.hi}`);
        const o = this.off;
        if (this.size === 1) this.signed ? dv.setInt8(o, value) : dv.setUint8(o, value);
        else if (this.size === 2) this.signed ? dv.setInt16(o, value, true) : dv.setUint16(o, value, true);
        else this.signed ? dv.setInt32(o, value, true) : dv.setUint32(o, value, true);
      } else if (this.kind === 'text') {
        if (value === this.read(buf)) return;             // keep what follows the old string's end as it was
        const raw = textEncode(value);
        if (raw.length >= this.size) throw new ValueError(`${this.name} holds at most ${this.size - 1} characters`);
        buf.fill(0, this.off, this.off + this.size);
        buf.set(raw, this.off);
      } else {
        const v = typeof value === 'string' ? hexBytes(value) : Uint8Array.from(value);
        if (v.length !== this.size) throw new ValueError(`${this.name} is ${this.size} bytes`);
        buf.set(v, this.off);
      }
    }
  }

  function textDecode(b) {
    const out = [];
    for (const ch of b) {
      if (ch === 0) break;
      if (ch === 0x5C) out.push('\\\\');
      else if (ch === 0x0A) out.push('\\n');
      else if (ch >= 0x20 && ch < 0x7F) out.push(String.fromCharCode(ch));
      else out.push('\\x' + hex2(ch));
    }
    return out.join('');
  }

  function textEncode(s) {
    const out = [];
    for (let i = 0; i < s.length;) {
      const c = s[i];
      if (c === '\\') {
        if (s[i + 1] === '\\') { out.push(0x5C); i += 2; continue; }
        if (s[i + 1] === 'n') { out.push(0x0A); i += 2; continue; }
        const m = /^\\x([0-9a-fA-F]{2})/.exec(s.slice(i));
        if (!m) throw new ValueError('a backslash starts \\\\, \\n or \\xNN');
        out.push(parseInt(m[1], 16)); i += 4; continue;
      }
      const code = c.charCodeAt(0);
      if (code < 0x20 || code >= 0x7F) throw new ValueError('the game has letters for plain ASCII only (write others as \\xNN)');
      out.push(code); i += 1;
    }
    if (out.includes(0)) throw new ValueError('a name cannot contain \\x00');
    return Uint8Array.from(out);
  }

  function hexBytes(s) {
    s = s.replace(/[\s,]/g, '');
    if (s.toLowerCase().startsWith('0x')) s = s.slice(2);
    if (s.length % 2 || /[^0-9a-fA-F]/.test(s)) throw new ValueError('write bytes as hex pairs: 00 1f a0 ...');
    const out = new Uint8Array(s.length / 2);
    for (let i = 0; i < out.length; i++) out[i] = parseInt(s.substr(2 * i, 2), 16);
    return out;
  }
  const toHex = b => Array.from(b, hex2).join('');

  const SECTIONS = F.sections.map(s => ({
    key: s.key, title: s.title, ds: s.ds, count: s.count, size: s.size,
    fields: s.fields.map(f => new Field(f)),
  }));
  const SECTION = {};
  for (const s of SECTIONS) {
    s.byName = {};
    for (const f of s.fields) s.byName[f.name] = f;
    SECTION[s.key] = s;
  }
  const countOf = (s, n, e) => (s.count === 'nparticipants' ? n : s.count === 'nevents' ? e : s.count);
  const saveSize = (n, e) => SECTIONS.reduce((a, s) => a + s.size * countOf(s, n, e), 0);

  // ---------------------------------------------------------------- clues' activities, the city menu
  function activityText(v) {          // "North Ave. 59", "$4500"; null for none or a kind without words
    const kind = (v >> 8) & 0xF;
    if (v === 0xFFFF || kind >= ACTIVITY_WORDS.length) return null;
    return ACTIVITY_WORDS[kind][(v >> 4) & 7] + String((v & 0x3F) + 1) + (kind === 5 ? '00' : kind === 6 ? '000' : '');
  }
  const s16 = x => ((((x + 0x8000) % 0x10000) + 0x10000) % 0x10000) - 0x8000;
  const cdiv = (a, b) => Math.trunc(a / b);                      // C's division, towards zero
  function gridDistance(a, b) {
    const dx = Math.abs((a & 0xF) - (b & 0xF)), dy = Math.abs(((a >> 4) & 0xF) - ((b >> 4) & 0xF));
    return dy < dx ? dx * 2 + dy : dy * 2 + dx;
  }

  // ---------------------------------------------------------------- the game's own words
  // Read from the player's files (none of them ships with this page): FINAL.EXE and GAME.EXE of release 447.01
  // (their data segments), TEXT.DTA and CLUES.TXT. The comments give the shipped text, so it stays on record
  // however the files are changed. tools/cvsave.py has the same tables.
  function exeImage(d) {              // the load image of an MZ executable; EXEPACK unpacked (relocations aside)
    if (d.length < 0x1C || d[0] !== 0x4D || d[1] !== 0x5A) throw new ValueError('not an MZ executable');
    const w = o => d[o] | (d[o + 1] << 8);
    const cblp = w(2), cp = w(4), crlc = w(6), hdr = w(8), ip = w(20), cs = w(22);
    const img = d.subarray(hdr * 16, Math.min(d.length, (cp - 1) * 512 + (cblp || 512)));
    const seg = cs * 16, at = seg + (ip === 16 ? 14 : 16);
    if (crlc || seg + 18 > img.length || img[at] !== 0x52 || img[at + 1] !== 0x42) return img.slice();
    const out = new Uint8Array((img[seg + 12] | (img[seg + 13] << 8)) * 16);
    let pos = seg - 1, o = out.length;
    while (pos >= 0 && img[pos] === 0xFF) pos--;
    for (;;) {
      if (pos < 2) throw new ValueError('EXEPACK data corrupt');
      const cmd = img[pos], n = img[pos - 2] | (img[pos - 1] << 8);
      pos -= 3;
      if ((cmd & 0xFE) === 0xB0) {    // a run of one byte
        o -= n;
        if (o < 0) throw new ValueError('EXEPACK data corrupt');
        out.fill(img[pos], o, o + n);
        pos -= 1;
      } else if ((cmd & 0xFE) === 0xB2) {   // bytes as they are
        o -= n;
        if (o < 0) throw new ValueError('EXEPACK data corrupt');
        out.set(img.subarray(pos - n + 1, pos + 1), o);
        pos -= n;
      } else throw new ValueError('EXEPACK data corrupt');
      if (cmd & 1) break;
    }
    out.set(img.subarray(0, o), 0);
    return out;
  }
  const EXES = { 'FINAL.EXE': [0x18760, 0x10D80], 'GAME.EXE': [0x19260, 0x12060] };  // image length, DGROUP offset
  const FINAL_TEXTS = {               // FINAL.EXE DS offsets; the debrief's chronology (1100:1DA2)
    by_role: 0x28C9,                  // " ("
    by_role_end: 0x28CC,              // ") "
    by_nobody: 0x28CF,                // " "
    by_slash: 0x28D1,                 // "/"
    own_message: 0x28D3,              // " sent message to "
    own_open: 0x28E5,                 // "^"  (FINAL's font draws '^' as a quotation mark)
    own_close: 0x28E7,                // "^"
    verb: 0x28E9,                     // ""
    sent_message: 0x28EA,             // "sent message to"
    sent_package: 0x28FA,             // "sent package to"
    with: 0x290A,                     // ""
    with_role: 0x290B,                // " ("
    with_role_end: 0x290E,            // ") "
    with_slash: 0x2911,               // "/"
    msg_open: 0x2913,                 // "^"
    msg_close: 0x2915,                // "^"
    has_role: 0x2917,                 // " ("
    has_role_end: 0x291A,             // ") "
    now_has: 0x291D,                  // "now has the "
    leaving: 0x292A,                  // ""
    left: 0x292B,                     // " left "
    traveled: 0x2932,                 // "You traveled to "
    broke_in: 0x2943,                 // "You broke in to "
    broke_slash: 0x2954,              // "/"
    arrested: 0x2956,                 // "You arrested "
    confiscated: 0x2964,              // "You confiscated "
    hid: 0x2975,                      // " went into hiding."
    completed: 0x2988,                // "Mission completed."
    unable: 0x299B,                   // "Unable to"
    unable2: 0x29A5,                  // "complete mission."
    came_out: 0x29B7,                 // " came out of hiding."
    escaped: 0x29CC,                  // " escaped from jail."
    exchanged: 0x29E0,                // " released by exchange."
    turned: 0x29F7,                   // "You turned "
    name_space: 0x4523,               // " " (between first name and surname)
    agent: 0x4013,                    // "Agent A" (its last letter becomes A + site mod 26)
    clearance: 0x3F00,                // "This information requires security clearance: "
    msg_key: 0x3FBD,                  // "*MSG0000" (TEXT.DTA: MSG, the crime, the step)
  };
  const FINAL_TABLES = {              // FINAL.EXE DS offsets of tables of string pointers
    months: [0x367C, 12],             // "Jan" ... "Dec"
    placeholders: [0x3ECA, 7],        // "$VICTIM", "$SNDORG", "$RCVORG", "$SNDLOC", "$RCVLOC", "$HLPORG", "$OBJECT"
    fillings: [0x3ED8, 7],            // their buffers: 25 spaces each until a text is put there
  };
  const GAME_TEXTS = {                // GAME.EXE DS offsets; a clue's text (10F7:570D)
    clue_key: 0x31EB,                 // "*C00" (CLUES.TXT: C, the activity, the fact)
    role_key: 0x31F0,                 // "*C0000" (C, the crime, 0, the role)
    decoy_key: 0x31F7,                // "*C0000" (C, 0, a face bit, 0, another)
    clearance: 0x3A46,                // "This information requires security clearance: "
    name_space: 0x1C27,               // " " (between first name and surname)
  };
  const GAME_TABLES = {
    placeholders: [0x31B8, 5],        // "$KEY", "$NAME", "$ORG", "$CITY", "$ROLE"
    fillings: [0x3A1E, 5],            // their buffers (spaces at first)
    methods: [0x317C, 8],             // "Clandestine Photo", "Electronic WireTap", "Covert Surveillance", "File Record Search",
  };                                  // "Local Informant", "INTERPOL Data Base", "Local Authorities", ""
  const latin1 = b => Array.from(b, c => String.fromCharCode(c)).join('');
  function textLines(d) {             // a text file as FINAL and GAME read it (MSC text mode: CR LF is LF, ^Z ends it)
    let t = latin1(d);
    const z = t.indexOf('\x1a');
    if (z >= 0) t = t.slice(0, z);
    return t.split('\r\n').join('\n');
  }
  // FINAL 1100:750D (GAME's twin reads CLUES.TXT): the block under the line `key`, every line with its placeholders
  // filled (the first of each, in table order) and a space after it; null if the key is not there
  function readText(text, key, fillings) {
    let pos = 0;
    const n = text.length;
    const line = () => {              // fscanf("%[^\n]\n"): a line, then white space skipped
      if (pos >= n) return null;
      let end = text.indexOf('\n', pos);
      if (end < 0) end = n;
      const got = text.slice(pos, end);
      pos = end + 1;
      if (got) while (pos < n && ' \t\n\r\v\f'.includes(text[pos])) pos++;
      return got;
    };
    for (;;) {
      const got = line();
      if (got === null) return null;
      if (got === key) break;
    }
    let got = line();
    while (got !== null && got.startsWith('*')) got = line();
    let out = '';
    while (got !== null && !got.startsWith('*')) {
      for (const [ph, value] of fillings) {
        const at = got.indexOf(ph);
        if (at >= 0) got = got.slice(0, at) + value + got.slice(at + ph.length);
      }
      if (out.length + got.length + 2 < 0x400) out += got + ' ';
      got = line();
    }
    return out;
  }
  class GameFiles {                   // the game files the page reads words from; any may be missing
    constructor(json) {
      Object.assign(this, { final: null, game: null, text: null, clues: null, problems: {} }, json || {});
    }
    add(name, data) {                 // one file by its name; false (the reason in problems) if it does not fit
      name = name.toUpperCase();
      try {
        if (EXES[name]) {
          const img = exeImage(data), [size, dgroup] = EXES[name];
          if (img.length !== size) throw new ValueError(`not release 447.01 (its program is ${img.length} bytes, not ${size})`);
          const ds = img.subarray(dgroup);
          const cstr = off => { let e = off; while (ds[e] !== 0) { if (e >= ds.length) throw new ValueError('a text runs off the end'); e++; } return latin1(ds.subarray(off, e)); };
          const ptr = off => ds[off] | (ds[off + 1] << 8);
          const [texts, tables] = name === 'FINAL.EXE' ? [FINAL_TEXTS, FINAL_TABLES] : [GAME_TEXTS, GAME_TABLES];
          const got = {};
          for (const [k, off] of Object.entries(texts)) got[k] = cstr(off);
          for (const [k, [off, n]] of Object.entries(tables)) got[k] = Array.from({ length: n }, (_, i) => cstr(ptr(off + 2 * i)));
          this[name === 'FINAL.EXE' ? 'final' : 'game'] = got;
        } else if (name === 'TEXT.DTA' || name === 'CLUES.TXT') {
          this[name === 'TEXT.DTA' ? 'text' : 'clues'] = textLines(data);
        } else return false;
      } catch (e) {
        if (!(e instanceof ValueError)) throw e;
        this.problems[name] = e.message;
        return false;
      }
      delete this.problems[name];
      return true;
    }
    missing(...names) {               // why a view cannot show its text yet, or null
      const have = { 'FINAL.EXE': this.final, 'GAME.EXE': this.game, 'TEXT.DTA': this.text, 'CLUES.TXT': this.clues };
      const lack = names.filter(nm => !have[nm]);
      if (!lack.length) return null;
      return 'needs ' + lack.join(' and ') + lack.filter(nm => this.problems[nm]).map(nm => `; ${nm}: ${this.problems[nm]}`).join('');
    }
    toJSON() { return { final: this.final, game: this.game, text: this.text, clues: this.clues }; }
  }
  GameFiles.NAMES = ['FINAL.EXE', 'GAME.EXE', 'TEXT.DTA', 'CLUES.TXT'];

  // ---------------------------------------------------------------- names and faces
  function personName(identity, nat) {
    if (nat === null || nat === undefined || nat < 0 || nat > 24) return null;
    return FIRST_NAMES[(identity & 1 ? 64 : 0) + 2 * nat + ((identity >> 1) & 15)] + ' ' +
      SURNAMES[2 * nat + ((identity >> 5) & 15)];
  }
  function faceText(v) {
    return `${v & 1 ? 'man' : 'woman'}, ${COLOURING.get((v >> 2) & 3)}; head ${(v >> 1) & 1}, mouth ${(v >> 4) & 7}, ` +
      `nose ${(v >> 7) & 7}, eyes ${(v >> 10) & 7}, hair ${(v >> 13) & 7}`;
  }
  const mastermindLabel = k => (k >= 0 && k < MASTERMINDS.length ? `${MASTERMINDS[k][1]} (${MASTERMINDS[k][0]})` : `MasterMind ${k}`);

  function clockText(m) {
    if (m < 0) return 'before the start';
    return `day ${Math.floor(m / 1440) + 1}, ${String(Math.floor((m % 1440) / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
  }

  function parseNumber(t, f, part) {
    t = t.trim();
    const names = new Map();
    const src = part ? part.choices : f ? f.enum : new Map();
    for (const [k, v] of src) names.set(v.toLowerCase(), k);
    const m = /^(-?\d+|-?0x[0-9a-fA-F]+)\b/.exec(t);
    if (m) return intOf(m[1]);
    if (names.has(t.toLowerCase())) return names.get(t.toLowerCase());
    throw new ValueError(`"${t}" is not a number`);
  }
  function intOf(t) {                     // "12", "-3", "0x1F", "-0x10"; leading zeros are decimal
    const neg = t[0] === '-', body = neg ? t.slice(1) : t;
    const v = body.startsWith('0x') ? parseInt(body.slice(2), 16) : parseInt(body, 10);
    return neg ? -v : v;
  }
  const leadingNumber = t => {
    const m = /^\s*(-?0x[0-9a-fA-F]+|-?\d+)/.exec(t);
    return m ? intOf(m[1]) : null;
  };

  // ---------------------------------------------------------------- the career record
  class CareerCase {
    constructor(missionSet = 0, plot = 0, flags = 0, ep = 0, mastermind = 0) {
      Object.assign(this, { mission_set: missionSet, plot, flags, ep, mastermind });
    }
    get arrests() { return this.flags & 0x0F; }
    get crime_happened() { return !!(this.flags & 0x40); }
    get caught() { return !!(this.flags & 0x80); }
    encode() {
      const ok = (v, lo, hi) => Number.isInteger(v) && v >= lo && v <= hi;
      if (!(ok(this.mission_set, 0, 15) && ok(this.plot, 0, 15))) throw new ValueError('a case has a mission set and a plot of 0-15');
      if (this.mission_set === 15 && this.plot === 15) throw new ValueError('mission set 15, plot 15 would be the end mark');
      if (!ok(this.flags, 0, 0xFF) || !ok(this.ep, -0x8000, 0x7FFF) || !ok(this.mastermind, 0, 0xFF))
        throw new ValueError('flags and the MasterMind are bytes, EP -32768 to 32767');
      const ep = this.ep & 0xFFFF;
      const b = [(this.mission_set << 4) | this.plot, this.flags, ep >> 8, ep & 0xFF];
      if (this.caught) b.push(this.mastermind);
      return b;
    }
    asDict() {
      return { mission_set: this.mission_set, plot: this.plot, flags: this.flags, ep: this.ep,
        mastermind: this.caught ? this.mastermind : null };
    }
    static fromDict(d) {
      const extra = Object.keys(d).filter(k => !['mission_set', 'plot', 'flags', 'ep', 'mastermind'].includes(k)).sort();
      if (extra.length) throw new ValueError('a career case has no ' + extra.join(', '));
      return new CareerCase(d.mission_set ?? 0, d.plot ?? 0, d.flags ?? 0, d.ep ?? 0, d.mastermind || 0);
    }
    describe(n) {
      const a = this.arrests;
      const out = `Case #${n + 1}, ${MONTHS[n % 12]} ${1990 + Math.floor(n / 12)}: mission set ${this.mission_set}, plot ` +
        `${this.plot}, ${a} arrest${a === 1 ? '' : 's'}, ${this.crime_happened ? 'the crime happened' : 'prevented'}, EP ${this.ep}`;
      return out + (this.caught ? `, MasterMind ${this.mastermind} ${mastermindLabel(this.mastermind)} caught` : '');
    }
  }

  function caseProblem(c) {
    if (!(c.plot >= 0 && c.plot <= 2) || (c.mission_set === 0 && c.plot))
      return `mission set ${c.mission_set} has no plot ${c.plot} (${c.mission_set === 0 ? 'set 0, the first case, has plot 0 only' : 'a set has plots 0-2'})`;
    if (c.caught && !(c.mastermind >= 0 && c.mastermind <= 25)) return `MasterMind ${c.mastermind}: there are 26 (0-25)`;
    return null;
  }

  function careerDecode(b) {
    const cases = [];
    let i = 0;
    while (i < b.length && b[i] !== 0xFF) {
      if (i + 4 > b.length) throw new FormatError('the career record runs past its 512 bytes');
      let ep = (b[i + 2] << 8) | b[i + 3];
      if (ep >= 0x8000) ep -= 0x10000;
      const c = new CareerCase(b[i] >> 4, b[i] & 0x0F, b[i + 1], ep);
      if (c.caught) {
        if (i + 5 > b.length) throw new FormatError('the career record runs past its 512 bytes');
        c.mastermind = b[i + 4];
      }
      cases.push(c);
      i += c.caught ? 5 : 4;
    }
    if (i >= b.length) throw new FormatError('the career record has no end mark (0xFF)');
    return [cases, i];
  }

  function careerEncode(cases, old) {
    const out = Uint8Array.from(old);
    const body = [].concat(...cases.map(c => c.encode()));
    if (body.length >= CAREER_RECORD_END)
      throw new ValueError(`the record holds ${CAREER_RECORD_END - 1} bytes of cases at most (the game stops adding at ${CAREER_RECORD_END})`);
    out.set(body, 0);
    out[body.length] = 0xFF;
    return out;
  }

  // ---------------------------------------------------------------- the save
  const PATH_RE = /^([a-z]+)(?:\[(\d+)\])?\.([A-Za-z0-9_]+(?:\[\d+\])?)(?:\.(.+))?$/;
  const makePart = (name, shift) => new Part({ name, shift, width: 1, kind: 'bool', ref: null, choices: {}, doc: '', when: 0, alias: false });

  class Save {
    constructor(data) {
      data = Uint8Array.from(data);
      if (data.length < B(0x42)) throw new FormatError(`${data.length} bytes is too short for a saved game`);
      const dv = new DataView(data.buffer);
      const n = dv.getInt16(B(0x3E), true), e = dv.getInt16(B(0x40), true);
      if (!(n >= 0 && n <= MAX_PARTICIPANTS) || !(e >= 0 && e <= MAX_EVENTS))
        throw new FormatError(`not a Covert Action saved game: it says ${n} participants and ${e} events`);
      if (data.length !== saveSize(n, e))
        throw new FormatError(`${data.length} bytes, but a saved game with ${n} participants and ${e} events has ` +
          `${saveSize(n, e)} (this editor knows release 447.01)`);
      this.recs = {};
      let at = 0;
      for (const s of SECTIONS) {
        const k = countOf(s, n, e);
        this.recs[s.key] = [];
        for (let i = 0; i < k; i++) this.recs[s.key].push(data.slice(at + i * s.size, at + (i + 1) * s.size));
        at += k * s.size;
      }
    }
    toBytes() {
      const parts = [];
      for (const s of SECTIONS) parts.push(...this.recs[s.key]);
      const out = new Uint8Array(parts.reduce((a, r) => a + r.length, 0));
      let at = 0;
      for (const r of parts) { out.set(r, at); at += r.length; }
      return out;
    }
    copy() { return new Save(this.toBytes()); }

    // ---- access
    count(key) { return this.recs[key].length; }
    get(key, i, name) { return SECTION[key].byName[name].read(this.recs[key][i]); }
    set(key, i, name, value) {
      const f = SECTION[key].byName[name];
      if (f.readonly) throw new ValueError(`${name} is ${f.readonly}`);
      if (f.kind === 'career' && Array.isArray(value)) value = careerEncode(value, this.recs[key][i].slice(f.off, f.off + f.size));
      f.write(this.recs[key][i], value);
    }
    b(name) { return this.get('block', 0, name); }
    static parsePath(path) {
      const m = PATH_RE.exec(path);
      if (!m || !(m[1] in SECTION)) throw new ValueError(`no such field: ${path}`);
      const f = SECTION[m[1]].byName[m[3]];
      if (!f) throw new ValueError(`${m[1]} has no field ${m[3]}`);
      return [m[1], m[2] !== undefined ? Number(m[2]) : 0, f, m[4] === undefined ? null : m[4]];
    }
    parsePath(path) { return Save.parsePath(path); }
    static path(key, i, name, part) {
      const p = SINGLE.has(key) ? `${key}.${name}` : `${key}[${i}].${name}`;
      return p + (part ? '.' + part : '');
    }
    path(key, i, name, part) { return Save.path(key, i, name, part); }
    findPart(f, name) {
      for (const p of this.parts(f)) if (p.name === name) return p;
      throw new ValueError(`${f.name} has no part ${name}`);
    }
    getPath(path) {
      const [key, i, f, part] = this.parsePath(path);
      if (!(i >= 0 && i < this.count(key))) throw new ValueError(`${key} has ${this.count(key)} records`);
      const v = f.read(this.recs[key][i]);
      return part ? this.findPart(f, part).get(v) : v;
    }
    setPath(path, value) {
      const [key, i, f, part] = this.parsePath(path);
      if (!(i >= 0 && i < this.count(key))) throw new ValueError(`${key} has ${this.count(key)} records`);
      if (part) {
        const p = this.findPart(f, part);
        if (typeof value === 'boolean') value = value ? 1 : 0;
        value = p.put(f.read(this.recs[key][i]), value);
      }
      this.set(key, i, f.name, value);
    }
    parts(f) {
      const out = f.parts.slice();
      for (const g of f.bits) {
        for (let k = 0; k < g.count; k++) {
          let label;
          if (g.ref in SECTION) label = g.names.get(k) || (k < this.count(g.ref) ? `${k} ${this.label(g.ref, k)}` : `${k} (none)`);
          else if (g.ref === 'mastermind') label = `${k} ${mastermindLabel(k)}`;
          else label = g.ref.replace('{}', String(k));
          out.push(makePart(g.prefix + label, g.shift + k));
        }
      }
      if (f.flaglike) {
        let used = new Set();
        for (const p of out) for (let k = p.shift; k < p.shift + p.width; k++) used.add(k);
        for (let k = 0; k < 8 * f.size; k++) if (!used.has(k)) out.push(makePart(`bit ${k}`, k));
        out.sort((a, b) => (a.alias === b.alias ? a.shift - b.shift : a.alias ? -1 : 1));
      }
      return out;
    }
    presence(c, o) {                    // FINAL 1100:8467, run by GAME (so with GAME's difficulty)
      const d = gridDistance(this.get('city', c, 'location') & 0xFF, this.get('org', o, 'location') & 0xFF);
      let v = s16(cdiv(s16(s16(this.get('city', c, 'size') + 4) * this.get('org', o, 'strength')), s16(d + 1)));
      if (v > 0) {
        const div = this.get('org', o, 'presence_div');
        if (div === 0) return null;
        v = Math.min(s16(cdiv(s16(6 * v), div) + 1), 5);
      }
      if (c === this.get('career', 0, 'mm_city') && o === this.get('career', 0, 'mm_org')) v = 1;
      if (v <= 0 && this.b('game_difficulty') === 0 && c === 1 && this.count('participant')) {
        const s = this.get('participant', 0, 'site');
        if (s >= 0 && s < this.count('site') && this.get('site', s, 'org') === o) v = 1;
      }
      return v;
    }
    buildingOf(o, c) {                  // GAME 10F7:4E4F: the first record of o's building in c, or null
      for (let k = 0; k < Math.min(this.b('nbuildings'), this.count('building')); k++)
        if (this.get('building', k, 'org') === o && this.get('building', k, 'city') === c) return k;
      return null;
    }
    cityMenu(c) {                       // GAME 10F7:2C7B: [text, org, building or null, clue or null]
      const out = [];
      for (let o = 1; o < 16; o++) {
        const k = this.buildingOf(o, c);
        if (k === null || this.get('building', k, 'flags') === 0) continue;
        let text = 'unknown building';
        if (this.get('building', k, 'flags') & 4)
          text = o < this.count('org') ? this.get('org', o, 'name') + (PRESENCE.get(this.presence(c, o)) || '') : '?';
        out.push([text, o, k, null]);
      }
      for (let i = 0; i < this.count('clue'); i++) {
        const p = this.get('clue', i, 'participant'), act = this.get('clue', i, 'activity');
        if (p === -1 || act >> 8 !== 2 || this.get('clue', i, 'subject') >> 8 !== 8) continue;
        if (!(p >= 0 && p < this.count('participant'))) continue;
        const s = this.get('participant', p, 'site');
        if (!(s >= 0 && s < this.count('site')) || this.get('site', s, 'city') !== c) continue;
        const o = this.get('site', s, 'org');
        out.push([activityText(act), o, this.buildingOf(o, c), i]);
      }
      return out;
    }
    placeRows(org = null) {             // [city, the menu shows, whose, record, how Max knows, record to open]
      const out = [];
      for (let c = 0; c < this.count('city'); c++) {
        for (const [text, o, k, clue] of this.cityMenu(c)) {
          if (org !== null && o !== org) continue;
          const whose = o >= 0 && o < this.count('org') ? this.label('org', o) : `organisation ${o}`;
          const record = k !== null ? `building ${k}` : 'none yet: not visited';
          let how, target;
          if (clue === null) {
            const fl = this.get('building', k, 'flags');
            how = this.parts(SECTION.building.byName.flags).filter(p => p.get(fl)).map(p => p.name).join(', ') || 'none';
            target = `building[${k}]`;
          } else {
            const p = this.get('clue', clue, 'participant');
            how = `clue ${clue}: where ${p} ${this.label('participant', p)} works`;
            target = `clue[${clue}]`;
          }
          out.push([this.label('city', c), text, whose, record, how, target]);
        }
      }
      return out;
    }
    // ---- the plan: GAME's rules for what happens next (10F7:92B9, 10F7:8755); see tools/cvsave.py
    plotSize() { return Math.max(0, this.count('participant') - 4 * this.b('game_difficulty')); }
    alerts() { return Array.from({ length: this.count('site') }, (_, k) => this.get('site', k, 'alert')); }
    planEvent(e) {
      const g = n => this.get('event', e, n);
      return [g('participant'), g('phase'), g('step'), g('kind'), g('weight'), g('items')];
    }
    who(P) { return P >= 0 && P < this.count('participant') ? `${P} ${this.label('participant', P)}` : `participant ${P}`; }
    eventReady(e, alert) {
      const [P, phase, step, kind, weight] = this.planEvent(e);
      if (phase !== 999) return [-1, phase >= 0 ? 'done' : 'called off', []];
      if (!(P >= 0 && P < this.count('participant'))) return [-1, 'nobody does it', []];
      const p = this.get('participant', P, 'site');
      if (!(p >= 0 && p < alert.length)) return [-1, 'lives at no site', []];
      if (alert[p] === -3 && weight !== 0) return [-1, 'turned: a double agent does not do this one', []];
      for (let j = 0; j < e; j++)
        if (this.get('event', j, 'phase') === 999 && this.get('event', j, 'participant') === P) return [-1, `after #${j}`, []];
      if ((kind & 0xFFF) === 0) {
        if (this.b('nlog') <= 5) return [-1, 'not before the activity log has 6 entries', []];
        if (alert[p] >= 0 || alert[p] === -3) return [1, 'can happen', []];
        return [-1, alert[p] === -1 ? 'in jail' : 'in hiding', []];
      }
      const q = kind & 0xFF;
      if (q >= this.count('participant')) return [-1, 'the other side is no participant', []];
      const pq = this.get('participant', q, 'site');
      if (!(pq >= 0 && pq < alert.length)) return [-1, 'the other side lives at no site', []];
      const gone = alert[pq] < 0 && alert[pq] !== -3 && !!(kind & 0x1000);
      let found = -1;
      for (let j = 0; j < this.count('event'); j++) {
        if (this.get('event', j, 'participant') !== q) continue;
        if (this.get('event', j, 'step') === step) { found = j; break; }
        if (this.get('event', j, 'phase') === 999 && !gone) return [-1, `waits for ${this.who(q)} (#${j} first)`, []];
      }
      if (alert[p] === -1) return [-1, 'in jail', []];
      if (alert[pq] === -1) return [-1, `${this.who(q)} is in jail`, []];
      const out = [];
      if (alert[p] === -2 && alert[pq] !== -1) { alert[p] = 0; out.push(p); }
      if (alert[pq] === -2 && alert[p] !== -1) { alert[pq] = 0; out.push(pq); }
      if (found === -1) return [-1, `${this.who(q)} has no side of it`, out];
      return [found, 'can happen' + (gone ? ` without ${this.who(q)}` : ''), out];
    }
    nextTurn() {                        // [can happen, why, out of hiding, alerts after, how many the check counted]
      const alert = this.alerts(), ready = [], why = new Map(), out = [];
      const pending = [];
      for (let e = 0; e < this.count('event') - 1; e++) if (this.get('event', e, 'phase') === 999) pending.push(e);
      let counted = 0;
      for (const e of pending) {
        const [r, w, o] = this.eventReady(e, alert);
        why.set(e, w);
        out.push(...o);
        if (r !== -1) counted++;
      }
      for (const e of pending) {
        const [r, w] = this.eventReady(e, alert.slice());
        if (r !== -1) ready.push(e); else why.set(e, w);
      }
      return [ready, why, out, alert, counted];
    }
    blockedEvents(alert, waysOut = null) {   // Map event -> why it can never happen (an analysis; see tools/cvsave.py)
      const n = this.count('participant'), E = this.count('event');
      const ev = Array.from({ length: E }, (_, e) => this.planEvent(e));
      const pending = [];
      for (let e = 0; e < E; e++) if (ev[e][1] === 999 && ev[e][0] >= 0 && ev[e][0] < n) pending.push(e);
      const isPending = new Set(pending);
      const site = P => this.get('participant', P, 'site');
      const okSite = k => k >= 0 && k < alert.length;
      const dead = new Map();
      const blocks = j => dead.has(j) && !pending.some(k => k !== j && !dead.has(k) && ev[k][2] === ev[j][2] && (ev[k][3] & 0xFFF));
      const matchOf = e => { for (let j = 0; j < E; j++) if (ev[j][0] === (ev[e][3] & 0xFF) && ev[j][2] === ev[e][2]) return j; return null; };
      const own = e => {                // why e's own check can never pass, or null
        if (!isPending.has(e)) return 'done';
        const [P, , , kind, weight] = ev[e];
        if (!okSite(site(P))) return 'lives at no site';
        const a = alert[site(P)];
        if (a === -1) return 'in jail';
        if (a === -3 && weight !== 0) return 'a double agent does not do this';
        let j = pending.find(j => j < e && ev[j][0] === P && blocks(j));
        if (j !== undefined) return `after #${j}, which never happens`;
        if (!(kind & 0xFFF)) {
          const first = !pending.some(j => j < e && ev[j][0] === P);   // still hidden when it comes
          if (a === -2 && first && !pending.some(k => (ev[k][3] & 0x1000) && (ev[k][3] & 0xFFF) && (ev[k][3] & 0xFF) === P && ev[k][0] !== P && reaches(k)))
            return 'in hiding, and nothing brings them out';
          return null;
        }
        const q = kind & 0xFF;
        if (q >= n || !okSite(site(q))) return 'the other side is no participant';
        const aq = alert[site(q)];
        if (aq === -1) return `${this.who(q)} is in jail`;
        const m = matchOf(e);
        if (m === null) return `${this.who(q)} has no side of it`;
        j = pending.find(j => j < m && ev[j][0] === q && blocks(j));
        if (j !== undefined) return `waits for ${this.who(q)}'s #${j}, which never happens`;
        return null;
      };
      const reaches = k => {            // whether k's participant gets to k (and its check to the other side)
        const P = ev[k][0];
        return okSite(site(P)) && alert[site(P)] !== -1 && !(alert[site(P)] === -3 && ev[k][4]) &&
          !pending.some(j => j < k && ev[j][0] === P && blocks(j));
      };
      // the events whose check finds e as the other side's event (the first of e's participant in that step)
      const firsts = new Map();
      for (let j = 0; j < E; j++) if (!firsts.has(`${ev[j][0]},${ev[j][2]}`)) firsts.set(`${ev[j][0]},${ev[j][2]}`, j);
      const triggers = new Map(pending.map(e => [e, firsts.get(`${ev[e][0]},${ev[e][2]}`) !== e ? [] :
        pending.filter(x => x !== e && (ev[x][3] & 0xFFF) && (ev[x][3] & 0xFF) === ev[e][0] && ev[x][2] === ev[e][2])]));
      let changed = true;
      while (changed) {
        changed = false;
        for (const e of pending) {
          if (dead.has(e)) continue;
          const why = own(e);
          // one that goes ahead without a double agent happens alone
          if (why === null || triggers.get(e).some(x => own(x) === null && !((ev[x][3] & 0x1000) && alert[site(ev[e][0])] === -3))) continue;
          dead.set(e, why);
          changed = true;
        }
      }
      if (waysOut)
        for (let P = 0; P < n; P++) {
          const first = pending.find(e => ev[e][0] === P);
          if (first !== undefined && !dead.has(first) ||
            pending.some(k => (ev[k][3] & 0x1000) && (ev[k][3] & 0xFFF) && (ev[k][3] & 0xFF) === P && ev[k][0] !== P && reaches(k)))
            waysOut.add(P);
        }
      return dead;
    }
    eventText(e, mark = true) {
      let text = this.get('event', e, 'text');
      const kind = this.get('event', e, 'kind');
      if ((kind & 0xFFF) && (kind & 0xFF) < this.count('participant')) text += ' ' + this.label('participant', kind & 0xFF);
      return text + (mark && this.get('event', e, 'weight') >= 5 ? '  (the crime)' : '');
    }
    itemsText(bits) {
      const names = m => [0, 1, 2, 3].filter(k => (m >> k) & 1).map(k => this.get('item', k, 'name') || `item ${k}`).join(', ');
      const out = [];
      if (bits & 0xF) out.push('gets ' + names(bits & 0xF));
      if ((bits >> 8) & 0xF) out.push('uses up ' + names((bits >> 8) & 0xF));
      return out.join('; ');
    }
    jailbreakPossible(p) {              // 10F7:951C: from difficulty 2, once per prisoner, while the one with the MasterMind is free
      if (this.b('game_difficulty') < 2 || (this.get('site', p, 'known') & 0x40)) return false;
      const helper = [];
      for (let P = 0; P < this.plotSize(); P++) if (this.get('participant', P, 'flags') & 0x100) helper.push(this.get('participant', P, 'site'));
      const h = helper[helper.length - 1];
      return !helper.length || !(h >= 0 && h < this.count('site')) || this.get('site', h, 'alert') !== -1;
    }
    planRows() {                        // [kind, who, what, items, state, outlook, record to open]
      const rows = [], n = this.count('participant'), real = this.plotSize();
      const [ready, why, out, after, counted] = this.nextTurn();
      const now = this.alerts(), exits = new Set(), dead = this.blockedEvents(now, exits);
      const crime = [];
      for (let e = 0; e < this.count('event'); e++) if (this.get('event', e, 'phase') === 999 && this.get('event', e, 'weight') >= 5) crime.push(e);
      const stuck = counted === 0;
      const nlog = this.b('nlog'), diff = this.b('game_difficulty');
      const sites = Array.from({ length: real }, (_, P) => this.get('participant', P, 'site'));
      const free = sites.filter(k => k >= 0 && k < after.length && after[k] >= 0);
      let what = ready.length ? 'ready: ' + ready.map(e => '#' + e).join(', ') : 'nothing can happen';
      if (out.length) {
        const names = [];
        for (let P = 0; P < real; P++) if (out.includes(sites[P])) names.push(this.who(P));
        what += '; out of hiding: ' + names.join(', ');
      }
      rows.push(['turn', 'Next half-day', what, '', 'the enemy acts: ' + (nlog < 6 ? 'always (log under 6)' : stuck ? 'always' : `${Math.min(10, diff + 4)} in 10`),
        this.b('options') & 0x40 ? 'saved between cases: FINAL makes the next case, so this plan is over' :
        counted && !ready.length ? 'GAME hangs: it counts an event that cannot happen, and finds no other' :
        stuck && !free.length ? 'the case ends: nobody in the plot is free' :
          stuck ? `stuck: free participants go into hiding one by one${nlog > 8 ? '' : ' (from 9 log entries)'}; then the case ends` :
            'one ready event happens, and its items move', 'block.nlog']);
      const weights = Array.from({ length: Math.max(0, this.count('event') - 1) }, (_, e) => this.get('event', e, 'weight'));
      const crimes = weights.map((w, e) => (w >= 5 ? e : -1)).filter(e => e >= 0);
      const done = crimes.filter(e => { const ph = this.get('event', e, 'phase'); return ph >= 0 && ph !== 999; });
      rows.push(['crime', 'The crime', crimes.map(e => `#${e} ${this.eventText(e, false)} (weight ${weights[e]})`).join(', ') || 'no event: none has weight 5 or more',
        '', done.length ? 'happened' : crimes.length ? 'not yet' : '',
        !crimes.length ? 'FINAL counts it as prevented whatever happens (CRIME12.DTA as shipped)' :
          done.length ? `happened in phase ${this.get('event', done[0], 'phase')}` :
            crimes.every(e => dead.has(e)) ? 'can never happen now' : 'can still happen', `event[${crimes.length ? crimes[0] : 0}]`]);
      const status = { '-1': 'in jail', '-2': 'in hiding', '-3': 'turned (a double agent)' };
      const stateOf = phase => (phase >= 0 && phase !== 999 ? `done, phase ${phase}` : phase < 0 ? 'called off' : 'to do');
      for (let P = 0; P < real; P++) {
        const p = this.get('participant', P, 'site'), ok = p >= 0 && p < this.count('site');
        const a = ok ? now[p] : 0;
        const mine = [];
        for (let e = 0; e < this.count('event') - 1; e++) if (this.get('event', e, 'participant') === P) mine.push(e);
        const todo = mine.filter(e => this.get('event', e, 'phase') === 999);
        const held = [];
        for (let k = 0; k < this.count('item'); k++)
          if (ok && this.get('item', k, 'holder') === p && this.get('item', k, 'name')) held.push(this.get('item', k, 'name'));
        let outlook;
        if (!ok) outlook = 'lives at no site';
        else if (a === -1) {
          let needed = todo.length > 0;
          for (let e = 0; e < this.count('event') - 1; e++) {
            const k = this.get('event', e, 'kind');
            if (this.get('event', e, 'phase') === 999 && (k & 0xFFF) && (k & 0xFF) === P) needed = true;
          }
          outlook = 'in jail' + (!needed ? '; nothing left needs them' : this.jailbreakPossible(p) ? '; a jailbreak may come when an event that needs them comes due' : '');
        }
        else if (a === -3) outlook = 'a double agent: does their part but for events with a weight, and reports each';
        else if (a === -2) outlook = out.includes(p) ? 'comes out of hiding at the next half-day' :
          exits.has(P) ? 'hidden until a meeting or message with them comes due' :
            !todo.length ? 'hidden for good: nothing left to do' : 'hidden for good: none of their events can happen';
        else if (!todo.length) outlook = 'nothing left to do: may hide at an enemy turn' + (nlog > 8 ? '' : ' (from 9 log entries)');
        else if (stuck) outlook = 'nothing can happen next: may hide' + (nlog > 8 ? '' : ' (from 9 log entries)');
        else if (todo.every(e => dead.has(e))) outlook = 'none of their events can happen: may hide once nothing else can';
        else outlook = 'stays while the plan goes on';
        const name = ok && this.get('site', p, 'identity') ? personName(this.get('site', p, 'identity'), this.nationality('site', p)) : null;
        rows.push(['participant', this.who(P), ok ? `${name || '?'}, site ${p}` : '?', held.join(', '),
          status[a] || `free (alert ${a})`, outlook, `participant[${P}]`]);
        for (const e of mine) {
          const [, phase, , , , items] = this.planEvent(e);
          let look = '';
          if (phase === 999) look = dead.has(e) ? 'never: ' + dead.get(e) : ready.includes(e) ? 'ready: may happen at the next enemy turn' :
            why.get(e) === 'in hiding' && out.includes(p) ? 'in hiding until the next half-day' : why.get(e) || '';
          rows.push(['event', '', `#${e} ${this.eventText(e)}`, this.itemsText(items), stateOf(phase), look, `event[${e}]`]);
        }
        if (ok && (a >= 0 || a === -3)) {
          const test = now.slice();
          test[p] = -1;
          const after = this.blockedEvents(test);
          const stop = Array.from(after.keys()).filter(e => !dead.has(e)).sort((x, y) => x - y);
          const live = crime.filter(e => !after.has(e));
          let rest = 0;
          for (let e = 0; e < this.count('event'); e++) {
            const P2 = this.get('event', e, 'participant');
            if (this.get('event', e, 'phase') === 999 && P2 >= 0 && P2 < n && !after.has(e)) rest++;
          }
          rows.push(['ifarrested', '', 'If arrested now', '', '',
            (stop.length ? `${stop.length} event${stop.length === 1 ? '' : 's'} could never happen (${stop.map(e => '#' + e).join(', ')})` :
              'no other event depends on them') +
            (!crime.length ? '' : crime.every(e => dead.has(e)) ? '; the crime cannot happen anyway' :
              live.length ? '; the crime could still happen' : '; the crime could not happen any more') +
            (rest || !stop.length ? '' : '; then nothing could happen: anyone free may hide, and the case ends'), `participant[${P}]`]);
        }
      }
      if (real < n) rows.push(['herrings', 'Red herrings', `participants ${real}-${n - 1}`, '', '', 'no events; never go into hiding', `participant[${real}]`]);
      rows.push(['items', 'Items', 'where each goes, step by step', '', '', '', 'item']);
      for (let k = 0; k < this.count('item'); k++) {
        const name = this.get('item', k, 'name');
        if (!name) continue;
        const h = this.get('item', k, 'holder');
        const lives = [];
        for (let P = 0; P < n; P++) if (this.get('participant', P, 'site') === h) lives.push(this.label('participant', P));
        rows.push(['item', name, 'now: ' + (h === -1 ? 'nobody yet' : `site ${h}: ${lives.join(', ') || '?'}`), '', '', '', `item[${k}]`]);
        const moves = [];
        for (let e = 0; e < this.count('event') - 1; e++) if (this.get('event', e, 'items') & (0x101 << k)) moves.push(e);
        moves.sort((x, y) => this.get('event', x, 'step') - this.get('event', y, 'step') || x - y);
        for (const e of moves) {
          const [Pe, phase, , , , items] = this.planEvent(e);
          const gets = (items >> k) & 1, uses = (items >> (8 + k)) & 1;
          const what = (gets ? 'gets it' : '') + (gets && uses ? ' and ' : '') + (uses ? 'uses it up' : '');
          rows.push(['move', '', `#${e} ${this.who(Pe)}: ${this.eventText(e)}`, what, stateOf(phase),
            dead.has(e) ? 'never: ' + dead.get(e) : '', `event[${e}]`]);
        }
      }
      return rows;
    }

    // ---- the game's words (the strings come from the player's files: GameFiles)
    name(s, space, reveal) {          // FINAL 1100:851A: by name if the CIA knows it (the debrief reveals all but site 0)
      const ok = s >= 0 && s < this.count('site');
      const ident = ok ? this.get('site', s, 'identity') : 0;
      const known = ok && ident && s !== 0 && reveal ? 0xFFFF : ok ? this.get('site', s, 'known') : 0;
      const nat = ok ? this.nationality('site', s) : null;
      if ((known & 2) && nat !== null && nat >= 0 && nat <= 24)
        return FIRST_NAMES[(ident & 1 ? 64 : 0) + 2 * nat + ((ident >> 1) & 15)] + space + SURNAMES[2 * nat + ((ident >> 5) & 15)];
      return null;
    }
    agent(s, T) {
      const n = this.name(s, T.name_space, true);
      return n !== null ? n : T.agent.slice(0, -1) + String.fromCharCode(65 + s - 26 * cdiv(s, 26));
    }
    orgName(o) { return o >= 0 && o < this.count('org') ? this.get('org', o, 'name') : ''; }
    cityName(c) { return c >= 0 && c < this.count('city') ? this.get('city', c, 'name') : ''; }
    roleOf(P) { return P >= 0 && P < this.count('participant') ? this.get('participant', P, 'role') : ''; }
    eventMessage(e, files) {          // FINAL 1100:7992: event e's message from TEXT.DTA, filled as the debrief fills it
      const T = files.final;
      let a, b;
      if (e >= 0) { a = this.b('crime'); b = this.get('event', e, 'step'); } else { a = 99; b = cdiv(-e, 2); }
      const digit = v => String.fromCharCode(48 + v);
      const key = T.msg_key.slice(0, 4) + digit(cdiv(a, 10)) + digit(a - 10 * cdiv(a, 10)) + digit(cdiv(b, 10)) + digit(b - 10 * cdiv(b, 10));
      const fill = T.fillings.slice();
      fill[0] = this.get('career', 0, 'plot_place');
      fill[6] = this.get('career', 0, 'plot_item');
      const P = e >= 0 && e < this.count('event') ? this.get('event', e, 'participant') : -1;
      if (P >= 0 && P < this.count('participant')) {
        const site = this.get('participant', P, 'site');
        if (site >= 0 && site < this.count('site')) {
          fill[1] = this.orgName(this.get('site', site, 'org'));
          fill[3] = this.cityName(this.get('site', site, 'city'));
        }
      }
      const text = readText(files.text, key, T.placeholders.map((ph, i) => [ph, fill[i]]));
      return text === null ? T.clearance + key : text;
    }
    timeline(files) {                 // FINAL's chronology (1100:1DA2): [log record or null, date, line, seen, record to open]
      const T = files.final, rows = [];
      const month = T.months[this.get('career', 0, 'cases') % 12];
      const holder = [-1, -1, -1, -1];
      let last = '';
      const nev = this.count('event'), n = this.count('participant');
      const q = m => (m ? '"' + m.replace(/\s+$/, '') + '"' : m);
      const siteLine = (site, slash) => (site !== 0 && site >= 0 && site < this.count('site') ?
        this.orgName(this.get('site', site, 'org')) + slash + this.cityName(this.get('site', site, 'city')) : '');
      for (let r = 0; r < Math.min(Math.max(this.b('nlog'), 0), this.count('log')); r++) {
        const typ = this.get('log', r, 'type'), arg = this.get('log', r, 'arg'), t = this.get('log', r, 'time');
        if (typ === -1) continue;
        const day = cdiv(cdiv(t, 60), 24) + 1;
        const date = `${month} ${String.fromCharCode(48 + cdiv(day, 10))}${String.fromCharCode(48 + day - 10 * cdiv(day, 10))}`;
        const sv = this.get('log', r, 'seen');
        const seen = sv & 0x8000 ? 'read' : sv & 0xF ? 'yes' : '';
        const lines = [];
        if (typ === 0) {
          const e = arg, ok = e >= 0 && e < nev;
          const kind = ok ? this.get('event', e, 'kind') : 0, P = ok ? this.get('event', e, 'participant') : -1;
          if (!(e >= 0 && (kind & 0x100))) {      // (the receiving side only moves its items)
            const site = this.get('log', r, 'site'), other = this.get('log', r, 'other_site');
            lines.push(this.agent(site, T) + (e >= 0 ? T.by_role + this.roleOf(P) + T.by_role_end : T.by_nobody) + siteLine(site, T.by_slash));
            if (e < 0) {
              lines.push(T.own_message + this.agent(other, T));
              lines.push(q(this.eventMessage(e, files)));
            } else {
              let verb = T.verb + (ok ? this.get('event', e, 'text') : '');
              if (kind & 0x200) verb = T.sent_message;
              if (kind & 0x400) verb = T.sent_package;
              lines.push(verb);
              if (kind & 0xF00) {
                lines.push(T.with + this.agent(other, T) + T.with_role + this.roleOf(kind & 0xFF) + T.with_role_end + siteLine(other, T.with_slash));
                if (!(kind & 0x400)) lines.push(q(this.eventMessage(e, files)));
              }
            }
          }
          if (ok && P >= 0 && P < n) {
            const h = this.get('participant', P, 'site'), bits = this.get('event', e, 'items');
            for (let k = 0; k < Math.min(4, this.count('item')); k++) {
              if ((bits >> k) & 1) {
                holder[k] = h;
                lines.push(this.agent(h, T) + T.has_role + this.roleOf(P) + T.has_role_end + T.now_has + this.get('item', k, 'name'));
              }
              if ((bits >> (8 + k)) & 1) holder[k] = -1;
            }
          }
        } else if (typ === 1) lines.push(T.leaving + this.agent(arg >> 8, T) + T.left + this.cityName(arg & 0xFF));
        else if (typ === 4) lines.push(T.traveled + this.cityName(arg));
        else if (typ === 5) lines.push(T.broke_in + this.orgName(arg >> 8) + T.broke_slash + this.cityName(arg & 0xFF));
        else if (typ === 6) lines.push(T.arrested + this.agent(arg, T));
        else if (typ === 7) {
          lines.push(T.confiscated + (arg >= 0 && arg < this.count('item') ? this.get('item', arg, 'name') : ''));
          if (arg >= 0 && arg < 4) holder[arg] = -1;
        } else if (typ === 8) {
          lines.push(this.agent(arg, T) + T.hid);
          let busy = false;
          for (let j = 0; j < nev; j++) {
            const Pj = this.get('event', j, 'participant');
            if (this.get('event', j, 'phase') === 999 && Pj >= 0 && Pj < n && this.get('participant', Pj, 'site') === arg) busy = true;
          }
          if (busy) lines.push(T.unable, T.unable2); else lines.push(T.completed);
        } else if (typ === 9 || typ === 10 || typ === 13) lines.push(this.agent(arg, T) + T[{ 9: 'came_out', 10: 'escaped', 13: 'exchanged' }[typ]]);
        else if (typ === 11) { /* an INTERPOL sighting: the debrief skips it */ }
        else if (typ === 12) lines.push(T.turned + this.agent(arg, T));
        else lines.push(last);              // (no program logs these: the last text again)
        lines.forEach((line, k) => rows.push([k === 0 ? r : null, k === 0 ? date : '', line, k === 0 ? seen : '', `log[${r}]`]));
        if (lines.length) last = lines[lines.length - 1];
      }
      return rows;
    }
    clueText(i, files) {              // GAME 10F7:570D: [method, text] of clue i from CLUES.TXT; null for a free slot
      const P = this.get('clue', i, 'participant');
      if (P < 0) return null;
      const G = files.game;
      const key1 = s16(this.get('clue', i, 'subject')), key2 = this.get('clue', i, 'activity');
      const lo = key1 & 0xFF, what = key1 >> 8;
      const bump = (k, at, by) => { k[at] = String.fromCharCode(k[at].charCodeAt(0) + by); };
      let k = G.clue_key.split('');
      bump(k, 2, (key2 >> 8) & 0xF);
      for (let m = what; m > 1; m >>= 1) bump(k, 3, 1);
      const fill = G.fillings.slice();
      fill[0] = key2 !== 0xFFFF ? activityText(key2) || '' : '';
      let skip = 1;
      if (what === 2) fill[1] = this.name(lo, G.name_space, true) || '';
      else if (what === 4) fill[2] = this.orgName(lo);
      else if (what === 8) fill[3] = this.cityName(lo);
      else if (what === 0x10) {
        skip = 2;
        if (P < this.plotSize()) {
          const crime = this.b('crime');
          k = G.role_key.split('');
          bump(k, 5, lo);
          bump(k, 3, crime - 10 * cdiv(crime, 10));
          bump(k, 2, cdiv(crime, 10));
        } else {
          const site = this.get('participant', P, 'site');
          const ident = site >= 0 && site < this.count('site') ? this.get('site', site, 'identity') : 0;
          k = G.decoy_key.split('');
          bump(k, 5, ident % 6);
          bump(k, 3, (ident >> 3) % 4);
        }
      }
      const key = k.join('');
      let text = readText(files.clues, key, G.placeholders.map((ph, j) => [ph, fill[j]]));
      if (text === null) text = G.clearance + key;
      return [text ? text.charCodeAt(0) & 0xF : 0, text.slice(skip)];
    }
    clueRows(files) {                 // GAME 10F7:5035: [clue, about, gives, source, text, method, record to open]
      const out = [], whats = { 1: 'face', 2: 'name', 4: 'organisation', 8: 'city', 16: 'role' };
      const methods = files.game.methods;
      for (let i = 0; i < this.count('clue'); i++) {
        const got = this.clueText(i, files);
        if (got === null) continue;
        const [method, text] = got;
        const P = this.get('clue', i, 'participant');
        const so = this.get('clue', i, 'source_org'), sc = this.get('clue', i, 'source_city');
        const how = so > 1 ? `${methods[0]} or ${methods[1]}` : method < methods.length ? methods[method] : '?';
        out.push([i, `${P} ${this.label('participant', P)}`, whats[this.get('clue', i, 'subject') >> 8] || 'nothing',
          this.orgName(so) + '/' + this.cityName(sc), text.replace(/\s+$/, ''), how, `clue[${i}]`]);
      }
      return out;
    }

    nationality(key, i) {
      const org = key === 'site' ? this.get('site', i, 'org') : this.get('career', 0, 'mm_org');
      return org >= 0 && org < this.count('org') ? this.get('org', org, 'nationality') : null;
    }
    nameChoices(key, i, part, v) {
      const nat = this.nationality(key, i), out = new Map();
      if (nat === null || nat < 0 || nat > 24) return out;
      for (let k = 0; k < 16; k++)
        out.set(k, part.name === 'first name' ? FIRST_NAMES[(v & 1 ? 64 : 0) + 2 * nat + k] : SURNAMES[2 * nat + k]);
      return out;
    }
    sectionBase(key) {
      let at = 0;
      for (const s of SECTIONS) {
        if (s.key === key) return at;
        at += s.size * this.count(s.key);
      }
    }
    fileOffset(key, i, f) { return this.sectionBase(key) + i * SECTION[key].size + f.off; }

    // ---- labels and meanings
    label(key, i) {
      try { return this._label(key, i); } catch (e) { return `${key} ${i}`; }
    }
    _label(key, i) {
      if (!(i >= 0 && i < this.count(key))) return '(none)';
      const g = name => this.get(key, i, name);
      if (key === 'city') return g('name') || `city ${i}`;
      if (key === 'org') return g('name') || `organisation ${i}`;
      if (key === 'site') {
        if (g('identity') === 0) return 'free';
        return `${personName(g('identity'), this.nationality('site', i)) || '?'}, ${this.label('org', g('org'))}, ` +
          `${this.label('city', g('city'))}${i === 0 ? ' (MasterMind)' : ''}`;
      }
      if (key === 'participant') return g('role');
      if (key === 'intel') return this.label('participant', i);
      if (key === 'event') {
        const p = g('participant');
        if (p === -1) return 'end marker';
        const k = g('kind');
        const other = k & 0xA00 ? ' ' + this.label('participant', k & 0xFF) : '';
        return `${this.label('participant', p)}: ${g('text')}${other}`;
      }
      if (key === 'building') {
        if (i >= this.b('nbuildings')) return 'spare';
        const fl = g('flags');
        return `${this.label('org', g('org'))} in ${this.label('city', g('city'))}` +
          (fl === 0 ? ' (forgotten: not on the map)' : fl & 4 ? '' : ' (to Max: unknown building)');
      }
      if (key === 'clue') {
        const p = g('participant');
        return p === -1 ? 'free' : `about ${p} ${this.label('participant', p)}`;
      }
      if (key === 'log') {
        if (i >= this.b('nlog')) return 'spare';
        return `${clockText(g('time'))}, ${LOG_TYPES.has(g('type')) ? LOG_TYPES.get(g('type')) : 'type ' + g('type')}`;
      }
      if (key === 'item') return g('name') || `item ${i}`;
      return SECTION[key].title;
    }
    show(f, v) {
      if (f.kind === 'text') return v;
      if (f.kind === 'raw' || f.kind === 'career')
        return v.every(x => x === 0) ? `all zero (${f.size} bytes)` : Array.from(v.slice(0, 12), hex2).join(' ') + (v.length > 12 ? ' ...' : '');
      if (f.show === 'hex' || f.flaglike) {
        const u = f.size === 4 ? toUnsigned(v) : v & (2 ** (8 * f.size) - 1);
        return '0x' + pyfmt(u, 2 * f.size);
      }
      return String(v);
    }
    meaning(f, v, key = null, i = 0) {
      if (f.show === 'identity') {
        if (key === 'site' && v === 0) return 'a free slot';
        const name = key === 'site' || key === 'career' ? personName(v, this.nationality(key, i)) : null;
        return `${name || '(no name: see the organisation)'}: ${faceText(v)}`;
      }
      if (f.kind === 'career') {
        try {
          const [cases, end] = careerDecode(v);
          return `${cases.length} case${cases.length === 1 ? '' : 's'}, end mark at byte ${end}`;
        } catch (e) { if (e instanceof FormatError) return e.message; throw e; }
      }
      if (f.kind !== 'int') return '';
      if (f.show === 'activity') {
        const t = activityText(v);
        return v === 0xFFFF ? 'none' : t ? `${t} (${ACTIVITY_KINDS.get((v >> 8) & 0xF)})` : `kind ${(v >> 8) & 0xF}: the game has no words for it`;
      }
      if (f.enum.has(v)) return f.enum.get(v);
      if (f.label_of) return this.label(f.label_of[0], f.label_of[1]);
      if (f.ref) return this.label(f.ref, v);
      if (f.show === 'time') return clockText(v);
      if (f.show === 'date') return v >= 0 ? `${MONTHS[v % 12]} ${1990 + Math.floor(v / 12)}` : '';
      if (f.show === 'char') {
        if (!(v >= 0x20 && v < 0x7F)) return '';
        const ch = String.fromCharCode(v & 0xFF);
        return ch === "'" ? `"'"` : ch === '\\' ? "'\\\\'" : `'${ch}'`;
      }
      if (f.flaglike) {
        const out = [];
        for (const p of this.parts(f)) {
          const x = p.get(v);
          if (p.kind === 'bool') { if (x) out.push(p.name); }
          else if (p.kind === 'ref') { if (!p.when || v & p.when) out.push(`${p.name} ${x} (${this.label(p.ref, x)})`); }
          else if (p.kind === 'enum') out.push(`${p.name}: ${p.choices.has(x) ? p.choices.get(x) : x}`);
          else if (x || !p.name.startsWith('bit')) out.push(`${p.name} ${x}`);
        }
        return out.length ? out.join(', ') : 'none';
      }
      return '';
    }

    // ---- variable lists
    addParticipant() {
      const n = this.count('participant');
      if (n >= MAX_PARTICIPANTS) throw new ValueError(`the game has room for ${MAX_PARTICIPANTS} participants`);
      const p = new Uint8Array(SECTION.participant.size), intel = new Uint8Array(SECTION.intel.size);
      SECTION.participant.byName.role.write(p, 'New participant');
      SECTION.intel.byName.first_phase.write(intel, -1);
      this.recs.participant.push(p);
      this.recs.intel.push(intel);
      SECTION.block.byName.nparticipants.write(this.recs.block[0], n + 1);
    }
    removeParticipant() {
      const n = this.count('participant');
      if (n === 0) throw new ValueError('there are no participants');
      const refs = this.references('participant', n - 1);
      if (refs.length) throw new ValueError(`participant ${n - 1} is still referred to by ${refs.slice(0, 8).join(', ')}${refs.length > 8 ? ' ...' : ''}`);
      this.recs.participant.pop();
      this.recs.intel.pop();
      SECTION.block.byName.nparticipants.write(this.recs.block[0], n - 1);
    }
    addEvent() {
      const e = this.count('event');
      if (e >= MAX_EVENTS) throw new ValueError(`the game has room for ${MAX_EVENTS} events`);
      const ev = new Uint8Array(SECTION.event.size);
      SECTION.event.byName.phase.write(ev, 999);
      const steps = [];
      for (let i = 0; i < e; i++) if (this.get('event', i, 'participant') !== -1) steps.push(this.get('event', i, 'step'));
      SECTION.event.byName.step.write(ev, steps.length ? Math.max(...steps) + 1 : 1);
      const at = e && this.get('event', e - 1, 'participant') === -1 ? e - 1 : e;
      this.recs.event.splice(at, 0, ev);
      SECTION.block.byName.nevents.write(this.recs.block[0], e + 1);
      return at;
    }
    removeEvent() {
      const e = this.count('event');
      const at = e && this.get('event', e - 1, 'participant') === -1 ? e - 2 : e - 1;
      if (at < 0) throw new ValueError('there are no events to remove');
      const refs = this.references('event', at);
      if (refs.length) throw new ValueError(`event ${at} is still referred to by ${refs.slice(0, 8).join(', ')}`);
      this.recs.event.splice(at, 1);
      SECTION.block.byName.nevents.write(this.recs.block[0], e - 1);
    }
    inUse(key, r) {
      return !(key === 'building' && r >= this.b('nbuildings') || key === 'log' && r >= this.b('nlog'));
    }
    references(key, i) {
      const out = [];
      for (const s of SECTIONS) {
        for (let r = 0; r < this.count(s.key); r++) {
          if (!this.inUse(s.key, r)) continue;
          for (const f of s.fields) {
            if (f.kind !== 'int') continue;
            const v = f.read(this.recs[s.key][r]);
            if (f.ref === key && v === i && !f.enum.has(v))
              if (!(s.key === 'clue' && this.get('clue', r, 'participant') === -1)) out.push(this.path(s.key, r, f.name));
            for (const p of f.parts)
              if (p.ref === key && p.get(v) === i && (!p.when || v & p.when)) out.push(this.path(s.key, r, f.name, p.name));
            for (const g of f.bits)
              if (g.ref === key && i >= 0 && i < g.count && Math.floor(toUnsigned(v) / 2 ** (g.shift + i)) % 2) out.push(this.path(s.key, r, f.name));
          }
        }
      }
      if (key === 'event')
        for (let r = 0; r < Math.min(this.b('nlog'), this.count('log')); r++)
          if (this.get('log', r, 'type') === 0 && this.get('log', r, 'arg') === i) out.push(this.path('log', r, 'arg'));
      if (key === 'site' || key === 'org' || key === 'city') {
        const kinds = { site: [1, 2], org: [4], city: [8] }[key];
        for (let r = 0; r < this.count('clue'); r++) {
          const sub = this.get('clue', r, 'subject');
          if (this.get('clue', r, 'participant') !== -1 && kinds.includes(sub >> 8) && (sub & 0xFF) === i) out.push(this.path('clue', r, 'subject'));
        }
      }
      return out;
    }

    // ---- consistency
    check() {
      const out = [];
      const add = (level, path, text) => out.push({ level, path, text });
      const n = this.count('participant'), e = this.count('event');
      if (e === 0 || this.get('event', e - 1, 'participant') !== -1) add('error', 'event', 'the last event must be the end marker (participant -1)');
      for (let i = 0; i < e - 1; i++)
        if (this.get('event', i, 'participant') === -1) add('error', this.path('event', i, 'participant'), 'only the last event may be the end marker');
      for (const [name, hi] of [['nsites', 64], ['nbuildings', 256], ['nlog', 128]])
        if (!(this.b(name) >= 0 && this.b(name) <= hi)) add('error', 'block.' + name, `must be 0 to ${hi}`);
      const dn = v => (DIFFICULTY.has(v) ? DIFFICULTY.get(v) : String(v));
      if (this.b('difficulty') !== this.b('game_difficulty') && !(this.b('options') & 0x40))
        add('warning', 'block.game_difficulty', `GAME carries on with this difficulty (${dn(this.b('game_difficulty'))}), not block.difficulty (${dn(this.b('difficulty'))})`);
      for (const name of ['difficulty', 'game_difficulty'])
        if (!DIFFICULTY.has(this.b(name))) add('error', 'block.' + name, 'must be 0 to 3');
      for (const s of SECTIONS) {
        for (let r = 0; r < this.count(s.key); r++) {
          if (!this.inUse(s.key, r)) continue;
          if (s.key === 'clue' && this.get('clue', r, 'participant') === -1) continue;
          if (s.key === 'site' && this.get('site', r, 'identity') === 0) continue;
          if (s.key === 'event' && this.get('event', r, 'participant') === -1) continue;
          for (const f of s.fields) {
            const v = f.read(this.recs[s.key][r]);
            const path = this.path(s.key, r, f.name);
            if (f.kind === 'text' && !this.recs[s.key][r].slice(f.off, f.off + f.size).includes(0)) {
              add('error', path, 'has no end (NUL): the game would read past it');
            } else if (f.kind === 'career') {
              try {
                const [cases, end] = careerDecode(v);
                cases.forEach((c, k) => { const why = caseProblem(c); if (why) add('error', path, `case ${k + 1}: ${why}`); });
                if (end >= CAREER_RECORD_END) add('warning', path, `ends at byte ${end}: the game adds no more cases`);
                else if (end === CAREER_RECORD_END - 1)
                  add('warning', path, `ends at byte ${end}: if the next case catches its MasterMind, the game writes the end mark ` +
                    'into mm_caught (MasterMinds 0-7 then count as caught), as the original does');
              } catch (x) { if (x instanceof FormatError) add('error', path, x.message); else throw x; }
            } else if (f.kind === 'int' && f.ref && !f.enum.has(v)) {
              if (s.key === 'log' && v === -1) continue;
              if (!(v >= 0 && v < this.count(f.ref))) add('error', path, `${v} is not a ${f.ref} (0 to ${this.count(f.ref) - 1})`);
              else if (f.ref === 'site' && this.get('site', v, 'identity') === 0) add('warning', path, `site ${v} is a free slot`);
            }
          }
        }
      }
      for (let i = 0; i < e; i++) {
        const k = this.get('event', i, 'kind'), p = this.get('event', i, 'participant');
        if (p !== -1 && k & 0xA00 && !((k & 0xFF) < n))
          add('error', this.path('event', i, 'kind', 'other participant'), `${k & 0xFF} is not a participant`);
      }
      for (let p = 0; p < n; p++) {
        const s = this.get('participant', p, 'site');
        if (s >= 0 && s < 64 && !(this.get('site', s, 'members') & (0x8000 | (p < 15 ? 1 << p : 0))))
          add('warning', this.path('site', s, 'members'), `has neither bit ${p} nor the red herring bit, but participant ${p} (${this.label('participant', p)}) lives there`);
      }
      for (const [name, hi] of [['mission_set', 15], ['plot', 2], ['world', 2], ['mm_number', 25]])
        if (!(this.get('career', 0, name) >= 0 && this.get('career', 0, name) <= hi)) add('error', 'career.' + name, `must be 0 to ${hi}`);
      if (this.get('career', 0, 'mission_set') === 0 && this.get('career', 0, 'plot') !== 0)
        add('error', 'career.plot', 'mission set 0, the first case, has plot 0 only');
      for (let o = 0; o < this.count('org'); o++) {
        const nat = this.get('org', o, 'nationality');
        if (!(nat >= 0 && nat <= 24))
          add('error', this.path('org', o, 'nationality'), "must be 0 to 24: its people's names are entries 2n to 2n + 15 of the 64 in the name tables");
      }
      let heavy = false;
      for (let k = 0; k < e; k++) if (this.get('event', k, 'weight') >= 5) heavy = true;
      const fix = this.b('crime') === 12 && e > 19 && this.get('event', 18, 'participant') === 4 ? 'event[18].weight' : 'event';
      if (e && !heavy)
        add('warning', fix, "no event has a weight of 5 or more, so FINAL counts the crime as prevented whatever happens (CRIME12.DTA as shipped; the GOG forum's fix gives 6 to the meeting where the Manufacturer hands the Product to the Mastermind). A new CRIME12.DTA changes new cases only: this one keeps its copy of the events");
      if (e && !(this.b('options') & 0x40)) {
        const [ready, , , , counted] = this.nextTurn();
        if (counted && !ready.length)
          add('warning', 'event', 'GAME hangs at a half-day: it counts an event as ready (one that goes ahead without the other side, who hides), and then finds none that can happen (see The plan)');
      }
      return out;
    }

    // ---- comparing
    diff(other) {
      const out = [];
      for (const s of SECTIONS) {
        const a = this.count(s.key), b = other.count(s.key);
        for (let r = 0; r < Math.max(a, b); r++) {
          if (r >= a || r >= b) {
            out.push([`${s.key}[${r}]`, r >= a ? '(none)' : this.label(s.key, r), r >= b ? '(none)' : other.label(s.key, r)]);
            continue;
          }
          for (const f of s.fields) {
            const x = f.read(this.recs[s.key][r]), y = f.read(other.recs[s.key][r]);
            const same = f.kind === 'int' || f.kind === 'text' ? x === y : x.every((c, k) => c === y[k]);
            if (!same) out.push([this.path(s.key, r, f.name), this.show(f, x), other.show(f, y)]);
          }
        }
      }
      return out;
    }

    // ---- JSON
    toJSON() {
      const rec = (key, i) => {
        const d = {};
        for (const f of SECTION[key].fields) {
          let v = f.read(this.recs[key][i]);
          if (f.kind === 'raw') v = toHex(v);
          else if (f.kind === 'career') {
            try {
              const [cases, end] = careerDecode(v);
              v = { cases: cases.map(c => c.asDict()), after_end: toHex(v.slice(end + 1)) };
            } catch (x) {                       // the game could not read it either: the bytes as they are
              if (!(x instanceof FormatError)) throw x;
              v = { raw: toHex(v) };
            }
          }
          d[f.name] = v;
        }
        return d;
      };
      const out = { format: 'Covert Action saved game, release 447.01 (tools/cvsave.py)' };
      for (const s of SECTIONS)
        out[s.key] = SINGLE.has(s.key) ? rec(s.key, 0) : this.recs[s.key].map((_, i) => rec(s.key, i));
      return out;
    }
    applyJSON(obj) {
      obj = Object.assign({}, obj);
      delete obj.format;
      const unknown = Object.keys(obj).filter(k => !(k in SECTION)).sort();
      if (unknown.length) throw new ValueError('no such section: ' + unknown.join(', '));
      const lens = {};
      for (const key of ['participant', 'intel', 'event']) if (key in obj) lens[key] = obj[key].length;
      if ('participant' in lens && 'intel' in lens && lens.participant !== lens.intel)
        throw new ValueError('participant and intel must have the same number of records');
      const wantN = lens.participant ?? lens.intel ?? this.count('participant');
      const wantE = lens.event ?? this.count('event');
      if (!(wantN >= 0 && wantN <= MAX_PARTICIPANTS) || !(wantE >= 1 && wantE <= MAX_EVENTS))
        throw new ValueError(`at most ${MAX_PARTICIPANTS} participants and ${MAX_EVENTS} events`);
      while (this.count('participant') < wantN) this.addParticipant();
      while (this.count('participant') > wantN) { this.recs.participant.pop(); this.recs.intel.pop(); }
      while (this.count('event') < wantE) this.recs.event.push(new Uint8Array(SECTION.event.size));
      while (this.count('event') > wantE) this.recs.event.pop();
      const blk = this.recs.block[0];
      SECTION.block.byName.nparticipants.write(blk, wantN);
      SECTION.block.byName.nevents.write(blk, wantE);
      for (const [key, val] of Object.entries(obj)) {
        const single = SINGLE.has(key);
        if (single ? (typeof val !== 'object' || val === null || Array.isArray(val)) : !Array.isArray(val))
          throw new ValueError(`${key} must be ${single ? 'an object' : 'a list'}`);
        const recs = single ? [val] : val;
        if (recs.length !== this.count(key)) throw new ValueError(`${key} has ${this.count(key)} records, not ${recs.length}`);
        recs.forEach((d, i) => {
          for (const [name, v0] of Object.entries(d)) {
            let v = v0;
            const f = SECTION[key].byName[name];
            if (!f) throw new ValueError(`${key} has no field ${name}`);
            if (f.readonly) {
              if (v !== f.read(this.recs[key][i])) throw new ValueError(`${key}.${name} is ${f.readonly}`);
              continue;
            }
            if (f.kind === 'raw') v = hexBytes(String(v));
            else if (f.kind === 'career' && 'raw' in v) v = hexBytes(String(v.raw));
            else if (f.kind === 'career') {
              const old = f.read(this.recs[key][i]);
              const cases = (v.cases || []).map(c => CareerCase.fromDict(c));
              let body = careerEncode(cases, old);
              if ('after_end' in v) {
                const tail = hexBytes(v.after_end);
                const end = [].concat(...cases.map(c => c.encode())).length;
                const rest = new Uint8Array(f.size - end - 1);
                rest.set(tail.slice(0, rest.length));
                body = Uint8Array.from([...body.slice(0, end + 1), ...rest]);
              }
              v = body;
            }
            try {
              this.set(key, i, name, v);
            } catch (x) {
              if (x instanceof ValueError) throw new ValueError(`${this.path(key, i, name)}: ${x.message}`);
              throw x;
            }
          }
        });
      }
    }
  }

  return {
    Save, CareerCase, Part, Field, FormatError, ValueError, GameFiles, exeImage, readText, SECTIONS, SECTION, SINGLE, DIFFICULTY, MONTHS, LOG_TYPES,
    COLOURING, FIRST_NAMES, SURNAMES, MASTERMINDS, ACTIVITY_WORDS, ACTIVITY_KINDS, PRESENCE, activityText, gridDistance, OVERVIEW: F.OVERVIEW, SUMMARY: F.SUMMARY, NODE_HELP: F.NODE_HELP,
    MAX_PARTICIPANTS, MAX_EVENTS, CAREER_RECORD_END, BLOCK_IN_FILE, saveSize, personName, faceText, mastermindLabel,
    clockText, parseNumber, leadingNumber, careerDecode, careerEncode, caseProblem, textDecode, textEncode, hexBytes,
    toHex,
  };
});
