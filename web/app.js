// The web save editor's page: the same editor as tools/cvsave.py's window, in a browser. The model is
// model.js (fields from format.js); the faces come from faces.js and the player's own FACES*.PIC.
(function () {
  'use strict';
  const M = window.CVModel, FX = window.CVFaces;
  const $ = id => document.getElementById(id);
  const S = {                                   // the page's state
    save: null, name: '', loaded: null, node: 'overview', row: null, message: '', placeOrg: null,
    open: new Set(), sheets: null, view: 'photo', files: new M.GameFiles(),
  };

  // ---------------------------------------------------------------- small helpers
  function el(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === null || v === undefined || v === false) continue;
      if (k === 'class') e.className = v;
      else if (k === 'text') e.textContent = v;
      else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else if (k === 'dataset') Object.assign(e.dataset, v);
      else e.setAttribute(k, v === true ? '' : v);
    }
    for (const kid of kids.flat()) if (kid !== null && kid !== undefined && kid !== false) e.append(kid instanceof Node ? kid : String(kid));
    return e;
  }
  const hex = (v, size) => '0x' + (v < 0 ? v + 2 ** (8 * size) : v).toString(16).toUpperCase().padStart(2 * size, '0');
  const plural = (n, w) => `${n} ${w}${n === 1 ? '' : 's'}`;
  const store = {                               // this browser's memory; it may say no
    get(k) { try { return localStorage.getItem(k); } catch (e) { return null; } },
    set(k, v) { try { localStorage.setItem(k, v); return true; } catch (e) { return false; } },
    del(k) { try { localStorage.removeItem(k); } catch (e) { /* nothing to forget */ } },
  };
  const b64 = bytes => { let s = ''; for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000)); return btoa(s); };
  const unb64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));
  const readFile = file => new Promise((ok, bad) => { const r = new FileReader(); r.onload = () => ok(new Uint8Array(r.result)); r.onerror = () => bad(r.error); r.readAsArrayBuffer(file); });
  const download = (bytes, name, type) => {
    const a = el('a', { href: URL.createObjectURL(new Blob([bytes], { type: type || 'application/octet-stream' })), download: name });
    document.body.append(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 4000);
  };
  const sameBytes = (a, b) => a && b && a.length === b.length && a.every((x, i) => x === b[i]);
  const dirty = () => S.save && !sameBytes(S.save.toBytes(), S.loaded);

  // ---------------------------------------------------------------- opening and saving
  async function openFile(file) {
    if (dirty() && !confirm('Your changes to ' + S.name + ' are not saved. Open another file anyway?')) return;
    let save;
    try {
      save = new M.Save(await readFile(file));
    } catch (e) {
      alert(`${file.name}: ${e.message}`);
      return;
    }
    Object.assign(S, { save, name: file.name, loaded: save.toBytes(), node: 'overview', row: null, placeOrg: null });
    S.message = 'opened';
    $('welcome').hidden = true;
    $('main').hidden = false;
    for (const id of ['b-save', 'b-compare']) $(id).disabled = false;
    refresh();
  }

  function saveFile() {
    if (!S.save) return;
    const errors = S.save.check().filter(p => p.level === 'error');
    if (errors.length && !confirm(`Check finds ${plural(errors.length, 'error')} the game could not handle:\n\n` +
      errors.slice(0, 6).map(p => `${p.path}: ${p.text}`).join('\n') + '\n\nSave anyway?')) return;
    download(S.save.toBytes(), S.name || 'CV0.SVE');
    S.loaded = S.save.toBytes();
    S.message = `saved: your browser downloads ${S.name}; put it in the game's folder`;
    refresh();
  }

  // Every change goes through here: on a copy, so it happens whole or not at all.
  function change(fn, what) {
    const trial = S.save.copy();
    try {
      fn(trial);
    } catch (e) {
      if (!(e instanceof M.ValueError || e instanceof M.FormatError)) throw e;
      alert(e.message);
      return false;
    }
    S.save = trial;
    S.message = what;
    refresh();
    return true;
  }

  // ---------------------------------------------------------------- faces
  function loadStoredFaces() {
    const a = store.get('cvsave.faces'), b = store.get('cvsave.facesf');
    if (!a || !b) return;
    try { S.sheets = new FX.Sheets(unb64(a), unb64(b)); } catch (e) { store.del('cvsave.faces'); store.del('cvsave.facesf'); }
  }
  function loadStoredWords() {
    try { S.files = new M.GameFiles(JSON.parse(store.get('cvsave.words') || 'null')); } catch (e) { store.del('cvsave.words'); }
  }
  // Files from the game's folder: FACES.PIC and FACESF.PIC for the faces; FINAL.EXE, GAME.EXE, TEXT.DTA and
  // CLUES.TXT for the game's words (the timeline, the clues). The browser keeps what it can of them.
  async function chooseGameFiles(files) {
    files = Array.from(files);        // (the input's list empties when the page clears it, during the awaits)
    const pick = n => files.find(f => f.name.toUpperCase() === n);
    const took = [], refused = [];
    const a = pick('FACES.PIC'), b = pick('FACESF.PIC');
    if (a || b) {
      if (!a || !b) refused.push('faces: choose FACES.PIC and FACESF.PIC together');
      else {
        try {
          const [fa, fb] = [await readFile(a), await readFile(b)];
          S.sheets = new FX.Sheets(fa, fb);
          store.set('cvsave.faces', b64(fa)); store.set('cvsave.facesf', b64(fb));
          took.push('FACES.PIC', 'FACESF.PIC');
        } catch (e) { refused.push('FACES.PIC and FACESF.PIC: ' + e.message); }
      }
    }
    for (const name of M.GameFiles.NAMES) {
      const f = pick(name);
      if (!f) continue;
      if (S.files.add(name, await readFile(f))) took.push(name);
      else refused.push(`${name}: ${S.files.problems[name]}`);
    }
    for (const f of files)
      if (!['FACES.PIC', 'FACESF.PIC'].concat(M.GameFiles.NAMES).includes(f.name.toUpperCase())) refused.push(`${f.name}: not one the page uses`);
    const kept = took.length && store.set('cvsave.words', JSON.stringify(S.files));
    if (refused.length) alert('Not taken:\n' + refused.join('\n'));
    if (took.length) S.message = `took ${took.join(', ')}` + (kept ? ' (this browser keeps them)' : '');
    refresh();
  }
  // A face as the game draws it: 'photo', 'watch', 'portrait' or 'face'.
  function faceCanvas(bits, view, scale, clothes) {
    if (!S.sheets) return el('div', { class: 'nofaces', text: 'Game files… (FACES.PIC, FACESF.PIC) shows the face' });
    const img = FX.toRGBA(FX.render(S.sheets, view, bits, clothes || 0), scale);
    const c = el('canvas', { class: 'face', width: img.w, height: img.h, title: hex(bits, 2) });
    c.getContext('2d').putImageData(new ImageData(img.data, img.w, img.h), 0, 0);
    return c;
  }

  // ---------------------------------------------------------------- what to show
  const SECTION_ORDER = ['participant', 'event', 'city', 'org', 'site', 'building', 'clue', 'log', 'item'];
  const inUse = (key, i) => {
    const s = S.save;
    if (key === 'site') return s.get('site', i, 'identity') !== 0;
    if (key === 'clue') return s.get('clue', i, 'participant') !== -1;
    if (key === 'building') return i < s.b('nbuildings');
    if (key === 'log') return i < s.b('nlog');
    return true;
  };
  function sectionTitle(key) {
    const s = S.save, n = s.count(key), sec = M.SECTION[key];
    if (['site', 'clue', 'building', 'log'].includes(key)) {
      let used = 0;
      for (let i = 0; i < n; i++) used += inUse(key, i) ? 1 : 0;
      return `${sec.title} (${used} of ${n} in use)`;
    }
    return `${sec.title} (${n})`;
  }
  function careerCases() {
    try { return M.careerDecode(S.save.get('career', 0, 'record'))[0]; } catch (e) { return null; }
  }

  function buildTree() {
    const s = S.save, tree = $('tree');
    const item = (node, text, depth, opts = {}) => {
      const row = el('div', { class: (S.node === node ? 'sel ' : '') + (opts.dim ? 'dim' : ''), dataset: { node }, style: `--depth:${depth}` },
        el('span', { class: 'tw', text: opts.twisty === undefined ? '' : opts.twisty ? '▾' : '▸', dataset: { twisty: opts.twisty === undefined ? '' : node } }), text);
      return el('li', {}, row);
    };
    const ul = el('ul');
    ul.append(item('overview', 'Overview', 0), item('places', 'City menus: the places Max knows', 0),
      item('case', 'The case: what happened, what comes next', 0));
    ul.append(item('rec:block:0', 'Case state', 0), item('rec:career:0', 'Career', 0));
    const cases = careerCases();
    ul.append(item('career_record', `Career record (${cases === null ? 'unreadable' : plural(cases.length, 'case')})`, 1),
      item('masterminds', 'The 26 MasterMinds', 1));
    for (const key of SECTION_ORDER) {
      const node = 'sec:' + key, open = S.open.has(node);
      ul.append(item(node, sectionTitle(key), 0, { twisty: open }));
      if (key === 'log') ul.append(item('rec:activity:0', 'Activity reports', 1));
      if (open) for (let i = 0; i < s.count(key); i++) ul.append(item(`rec:${key}:${i}`, `${i}  ${s.label(key, i)}`, 1, { dim: !inUse(key, i) }));
    }
    tree.replaceChildren(ul);
    const sel = tree.querySelector('.sel');
    if (sel) sel.scrollIntoView({ block: 'nearest' });
  }

  function setColumns(cols) {
    const t = $('table');
    t.replaceChildren(el('thead', {}, el('tr', {}, cols.map(c => el('th', { text: c })))), el('tbody'));
    return t.tBodies[0];
  }
  const fieldRow = (id, cells, opts = {}) => el('tr', { class: 'row' + (opts.dim ? ' dim' : ''), dataset: { id } },
    cells.map((c, k) => el('td', { class: k === 1 ? 'v' : k === 2 ? 'm' : '', text: c })));

  function showFields(key, i) {
    const s = S.save, body = setColumns(['Field', 'Value', 'Meaning']);
    for (const [k, idx] of [[key, i]].concat(key === 'participant' ? [['intel', i]] : [])) {
      for (const f of M.SECTION[k].fields) {
        const v = f.read(s.recs[k][idx]);
        body.append(fieldRow(s.path(k, idx, f.name), [(k === key ? '' : 'intel.') + f.name, s.show(f, v), s.meaning(f, v, k, idx)],
          { dim: f.name.startsWith('unused') || f.readonly }));
      }
    }
  }
  function showOverview() {
    const s = S.save, body = setColumns(['Field', 'Value', 'Meaning']);
    S.problemTargets = {};
    s.check().forEach((p, k) => {               // errors: the game could not take the file; warnings: unlike its own
      S.problemTargets['prob:' + k] = p.path;
      body.append(el('tr', { class: 'row problem', dataset: { id: 'prob:' + k } },
        [p.level, p.path, p.text].map((c, j) => el('td', { class: j === 0 ? (c === 'error' ? 'err' : 'warn') : j === 2 ? 'm' : '', text: c }))));
    });
    for (const [label, path] of M.OVERVIEW) {
      let val, mean = '';
      if (path === '*difficulty') {
        const d = s.b('difficulty'), g = s.b('game_difficulty');
        val = d === g ? String(d) : `${d} / ${g}`;
        mean = d === g ? M.DIFFICULTY.get(d) || '?' : `FINAL: ${M.DIFFICULTY.get(d) ?? d}, GAME: ${M.DIFFICULTY.get(g) ?? g}`;
      } else {
        const [key, i, f, part] = s.parsePath(path), v = s.getPath(path);
        if (part) val = s.findPart(f, part).kind === 'bool' ? (v ? 'yes' : 'no') : String(v);
        else { val = s.show(f, v); mean = s.meaning(f, v, key, i); }
      }
      body.append(fieldRow(path, [label, val, mean]));
    }
  }
  function showList(key) {
    const s = S.save, names = M.SUMMARY[key], sec = M.SECTION[key];
    // the clues as the CIA reads them (GAME.EXE, CLUES.TXT), when the player chose those files
    const words = key === 'clue' && !S.files.missing('GAME.EXE', 'CLUES.TXT') ? new Map(s.clueRows(S.files).map(r => [r[0], r])) : null;
    const body = setColumns(['#'].concat(names, words ? ['As the CIA reads it', 'Method'] : []));
    for (let i = 0; i < s.count(key); i++) {
      const cells = [String(i)];
      for (const nm of names) {
        const f = sec.byName[nm], v = f.read(s.recs[key][i]), m = s.meaning(f, v, key, i);
        cells.push(m && f.kind === 'int' ? `${s.show(f, v)}  ${m}` : s.show(f, v));
      }
      if (words) cells.push(words.has(i) ? words.get(i)[4] : '', words.has(i) ? words.get(i)[5] : '');
      const tr = el('tr', { class: 'row' + (inUse(key, i) && s.label(key, i) !== 'end marker' ? '' : ' dim'), dataset: { id: `rec:${key}:${i}` } },
        cells.map(c => el('td', { text: c })));
      body.append(tr);
    }
  }
  function showCareer() {
    const body = setColumns(['#', 'Date', 'Mission set', 'Plot', 'Arrests', 'The crime', 'MasterMind', 'EP']);
    const cases = careerCases();
    if (cases === null) {
      body.append(el('tr', {}, el('td', { colspan: 8, class: 'err', text: 'The record cannot be read. Edit career.record as bytes in the Career fields.' })));
      return;
    }
    cases.forEach((c, k) => body.append(el('tr', { class: 'row', dataset: { id: 'case:' + k } }, [String(k + 1),
      `${M.MONTHS[k % 12]} ${1990 + Math.floor(k / 12)}`, c.mission_set, c.plot, c.arrests, c.crime_happened ? 'happened' : 'prevented',
      c.caught ? `${c.mastermind}  ${M.mastermindLabel(c.mastermind)}` : '', c.ep].map(x => el('td', { text: String(x) })))));
  }
  function showPlaces() {
    const body = setColumns(['City', 'The menu shows', 'Whose building it is', 'Building record', 'How Max knows of it']);
    S.placeTargets = {};
    S.save.placeRows(S.placeOrg).forEach((r, k) => {
      S.placeTargets['place:' + k] = r[5];
      const partial = r[1] === 'unknown building' || r[5].startsWith('clue');
      body.append(el('tr', { class: 'row' + (partial ? ' partial' : ''), dataset: { id: 'place:' + k } }, r.slice(0, 5).map(c => el('td', { text: c }))));
    });
  }
  function showCase() {
    const body = setColumns(['When, who', 'What', 'Items', 'State', 'Outlook']);
    const head = text => body.append(el('tr', { class: 'part' }, el('td', { colspan: 5, text })));
    head("What has happened: FINAL's debrief, if the case ended now");
    S.wordTargets = {};
    const lack = S.files.missing('FINAL.EXE', 'TEXT.DTA');
    if (lack) body.append(el('tr', {}, el('td', { colspan: 5, class: 'warn', text: `This part ${lack}: choose them from the game's folder with Game files… (this browser keeps them).` })));
    else S.save.timeline(S.files).forEach((r, k) => {
      S.wordTargets['words:' + k] = r[r.length - 1];
      body.append(el('tr', { class: 'row' + (r[0] !== null ? ' head' : ''), dataset: { id: 'words:' + k } },
        [r[0] === null ? r[1] : `${r[0]}  ${r[1]}`, r[2], '', r[3], ''].map(c => el('td', { text: c }))));
    });
    head('What comes next: the plan, participant by participant');
    showPlan(body);
  }
  function showPlan(body) {
    S.planTargets = {};
    S.save.planRows().forEach((r, k) => {
      S.planTargets['plan:' + k] = r[6];
      const cls = ['turn', 'participant', 'items', 'item', 'herrings'].includes(r[0]) ? ' head' :
        r[0] === 'ifarrested' ? ' soft' : r[5].startsWith('never') ? ' never' : '';
      body.append(el('tr', { class: 'row' + cls, dataset: { id: 'plan:' + k } }, r.slice(1, 6).map(c => el('td', { text: c }))));
    });
  }
  function showOrgCities(o) {           // the City menus, only this organisation's places
    S.placeOrg = o;
    S.node = 'places';
    S.row = null;
    refresh();
  }
  function showPeople() {
    const s = S.save, wrap = $('table');
    const g = el('div', { class: 'gallery' });
    for (let i = 0; i < s.count('site'); i++) {
      const id = s.get('site', i, 'identity');
      if (!id) continue;
      const lives = [];
      for (let p = 0; p < s.count('participant'); p++) if (s.get('participant', p, 'site') === i) lives.push(s.label('participant', p));
      const alert = s.get('site', i, 'alert');
      const state = alert < 0 ? { '-1': 'arrested', '-2': 'in hiding', '-3': 'turned' }[alert] || '' : '';
      g.append(el('div', { class: 'card', dataset: { node: `rec:site:${i}` }, title: 'Open site ' + i },
        el('div', { class: 'slot' }, faceCanvas(id, S.view, 2)),
        el('b', { text: M.personName(id, s.nationality('site', i)) || '?' }),
        `site ${i}: ${s.label('org', s.get('site', i, 'org'))}, ${s.label('city', s.get('site', i, 'city'))}`,
        lives.length ? el('div', { text: lives.join(', ') }) : null,
        state ? el('div', { class: 'warn', text: state }) : null, i === 0 ? el('div', { text: 'the MasterMind' }) : null));
    }
    wrap.replaceChildren(el('tbody', {}, el('tr', {}, el('td', {}, g))));
  }
  function showMasterminds() {
    const s = S.save, caught = s.get('career', 0, 'mm_caught'), wrap = $('table');
    const g = el('div', { class: 'gallery' });
    M.MASTERMINDS.forEach(([org, name, id, clothes], k) => {
      const got = Math.floor(caught / 2 ** k) % 2 === 1;
      g.append(el('div', { class: 'card' + (got ? ' caught' : ''), dataset: { mm: k }, title: got ? 'Arrested: click to set free' : 'Click to mark as arrested' },
        el('div', { class: 'slot' }, faceCanvas(id, 'portrait', 2, clothes)),
        el('b', { text: name }), `${k}: the ${org} MasterMind`, got ? el('div', { text: 'arrested' }) : null));
    });
    wrap.replaceChildren(el('tbody', {}, el('tr', {}, el('td', {}, g))));
  }

  function toolbar() {
    const tb = $('toolbar'), [kind, key, idx] = S.node.split(':'), i = Number(idx);
    const btn = (text, fn, title, disabled) => el('button', { text, onclick: fn, title, disabled });
    const items = [];
    const title = S.node === 'overview' ? 'Overview' :
      S.node === 'places' ? (S.placeOrg === null ? 'City menus: what each "Do you go to ..." offers Max' :
        `City menus: where Max knows of ${S.save.label('org', S.placeOrg)}`) :
      S.node === 'case' ? 'The case: what has happened, then what comes next' :
      S.node === 'masterminds' ? 'The 26 MasterMinds' : S.node === 'career_record' ? 'The Career of Max' :
      S.node === 'sec:site' ? 'Sites: the people the CIA can watch' :
        kind === 'sec' ? M.SECTION[key].title : kind === 'rec' ? (M.SINGLE.has(key) ? M.SECTION[key].title : `${key} ${i}: ${S.save.label(key, i)}`) : '';
    items.push(el('span', { class: 'title', text: title }));
    if (S.node === 'places') {
      const orgs = Array.from({ length: S.save.count('org') }, (_, o) => o)
        .filter(o => o === S.placeOrg || S.save.placeRows(o).length);
      const pick = el('select', { title: "Only this organisation's places", onchange: e => {
        S.placeOrg = e.target.value === '' ? null : Number(e.target.value); S.row = null; refresh(); } },
      el('option', { value: '', text: 'All organisations', selected: S.placeOrg === null }),
      orgs.map(o => el('option', { value: o, text: S.save.label('org', o), selected: o === S.placeOrg })));
      items.push(pick);
    }
    const rowPath = selectedPath();
    if (kind === 'rec' || S.node === 'overview') {
      items.push(btn('Edit', editSelected, 'Or double-click a row', !S.row));
      items.push(btn('Go to', gotoSelected, 'The record the selected field names', !rowPath || !refOf(rowPath)));
    }
    if (kind === 'rec' && !M.SINGLE.has(key)) items.push(btn('What refers here', () => showRefs(key === 'intel' ? 'participant' : key, i)));
    const org = kind === 'rec' && key === 'org' ? i : S.node === 'sec:org' && S.row && S.row.startsWith('rec:org:') ? Number(S.row.split(':')[2]) : null;
    if (org !== null) items.push(btn('Cities where it is known', () => showOrgCities(org), 'The City menus, only the places of this organisation'));
    if (S.node === 'sec:participant' || key === 'participant' && kind === 'rec')
      items.push(btn('Add participant', () => change(s => s.addParticipant(), 'added a participant')),
        btn('Remove the last participant', () => change(s => s.removeParticipant(), 'removed the last participant')));
    if (S.node === 'sec:event' || key === 'event' && kind === 'rec')
      items.push(btn('Add event', () => change(s => s.addEvent(), 'added an event before the end marker')),
        btn('Remove the last event', () => change(s => s.removeEvent(), 'removed the last event')));
    if (S.node === 'career_record') {
      const k = S.row && S.row.startsWith('case:') ? Number(S.row.slice(5)) : null, cases = careerCases();
      items.push(btn('Add case', addCase, null, cases === null), btn('Edit', editCase, null, k === null),
        btn('Remove', () => setCases(cases.filter((_, j) => j !== k), `removed case ${k + 1}`), null, k === null),
        btn('Move up', () => moveCase(k, -1), null, !k), btn('Move down', () => moveCase(k, 1), null, k === null || !cases || k >= cases.length - 1));
    }
    tb.replaceChildren(...items);
  }

  function helpText() {
    const s = S.save, h = $('help'), path = selectedPath();
    if (path && path !== '*difficulty') {
      const [key, i, f] = s.parsePath(path), sec = M.SECTION[key];
      const type = f.kind === 'text' ? `char[${f.size}]` : f.kind === 'int' ? (f.signed ? 's' : 'u') + 8 * f.size : `byte[${f.size}]`;
      const ds = key === 'block' ? f.ds : sec.ds + i * sec.size + f.off;
      const at = `${type}, file +0x${s.fileOffset(key, i, f).toString(16).toUpperCase().padStart(4, '0')}` + (ds ? `, FINAL DS:${ds.toString(16).toUpperCase().padStart(4, '0')}` : '');
      h.replaceChildren(el('pre', { text: `${path}    (${at})` }), el('div', { text: f.doc }),
        el('div', { class: 'hint', text: f.readonly ? `Read only: ${f.readonly}.` : 'A double click edits it.' }));
      return;
    }
    if (path === '*difficulty') { h.replaceChildren(el('div', { text: 'Sets block.difficulty (FINAL, the Load list) and block.game_difficulty (GAME) together.' })); return; }
    const [kind, key] = S.node.split(':');
    const k = S.node === 'career_record' ? 'career_record' : kind === 'sec' || kind === 'rec' ? key : S.node;
    const clueWords = S.files.missing('GAME.EXE', 'CLUES.TXT') ?
      ' Choose GAME.EXE and CLUES.TXT with Game files… to see each clue as the CIA reads it.' : ' ' + M.NODE_HELP.clues_read;
    const extra = {
      site: 'Everyone the CIA can watch in this case, with the participants who live there: one card per site in use. Click a card to open the site; every slot, free ones too, is under Sites in the tree. ' + M.NODE_HELP.site,
      clue: M.NODE_HELP.clue + clueWords,
      case: M.NODE_HELP.timeline + ' ' + M.NODE_HELP.plan,
      places: M.NODE_HELP.places + ' The list above the table shows one organisation\'s places only.',
      overview: M.NODE_HELP.overview + ' What the game could not handle (errors) or what looks unlike a game it made (warnings) comes first; a double click opens it.',
      masterminds: 'The 26 MasterMinds are the same in every copy of the game: the face, the name and the organisation go with the number. Click one to mark them arrested or free (career.mm_caught).' }[k];
    const text = (extra || M.NODE_HELP[k === 'intel' ? 'participant' : k] || '')
      .replace(' (Edit menu)', ' (the buttons above)').replace('with the buttons below', 'with the buttons above')
      .replace(/File > Game folder\.\.\./g, 'Game files…').replace(/Enter or a double click/g, 'A double click');
    h.replaceChildren(el('div', { text }));
  }

  function faceBox() {
    const box = $('facebox'), s = S.save;
    box.replaceChildren();
    let site = null, bits = null, caption = '';
    const [kind, key, idx] = (S.row && S.row.startsWith('rec:') ? S.row : S.node).split(':'), i = Number(idx);
    if (kind === 'rec' && key === 'site') site = i;
    if (kind === 'rec' && (key === 'participant' || key === 'intel')) site = s.get('participant', i, 'site');
    if (site !== null && site >= 0 && site < s.count('site') && s.get('site', site, 'identity')) {
      bits = s.get('site', site, 'identity');
      caption = M.personName(bits, s.nationality('site', site)) || '';
    }
    if (kind === 'rec' && key === 'career') { bits = s.get('career', 0, 'mm_identity'); caption = 'the MasterMind: ' + (M.personName(bits, s.nationality('career', 0)) || ''); }
    if (bits === null) return;
    box.append(faceCanvas(bits, S.view, 4), el('div', { text: caption }));
  }

  function refresh() {
    if (!S.save) return;
    const [kind, key, idx] = S.node.split(':');
    if (kind === 'rec' && !(Number(idx) < S.save.count(key))) S.node = 'sec:' + key;
    buildTree();
    if (S.node === 'overview') showOverview();
    else if (S.node === 'sec:site') showPeople();
    else if (S.node === 'places') showPlaces();
    else if (S.node === 'case') showCase();
    else if (S.node === 'masterminds') showMasterminds();
    else if (S.node === 'career_record') showCareer();
    else if (kind === 'sec') showList(key);
    else showFields(key, Number(idx));
    const rows = Array.from($('table').querySelectorAll('tr.row'));
    if (!rows.some(r => r.dataset.id === S.row)) S.row = rows.length ? rows[0].dataset.id : null;
    for (const r of rows) r.classList.toggle('sel', r.dataset.id === S.row);
    const sel = $('table').querySelector('tr.sel');
    if (sel) sel.scrollIntoView({ block: 'nearest' });
    toolbar();
    helpText();
    faceBox();
    status();
  }
  function status() {
    const s = S.save;
    $('status').textContent = s ? `${S.name}   ${s.toBytes().length} bytes   ${plural(s.count('participant'), 'participant')}, ` +
      `${plural(s.count('event'), 'event')}   ${dirty() ? 'changed, not saved' : 'no unsaved changes'}   ${S.message}` : 'No saved game open.';
  }
  function selectRow(id) {
    S.row = id;
    for (const r of $('table').querySelectorAll('tr.row')) r.classList.toggle('sel', r.dataset.id === id);
    toolbar(); helpText(); faceBox();
  }
  function navigate(path) {
    const m = /^([a-z]+)(?:\[(\d+)\])?/.exec(path);
    if (!m || !S.save) return;
    let key = m[1], i = Number(m[2] || 0);
    if (key === 'intel') key = 'participant';
    S.node = M.SINGLE.has(key) ? `rec:${key}:0` : m[2] === undefined ? 'sec:' + key : `rec:${key}:${i}`;
    if (!M.SINGLE.has(key)) S.open.add('sec:' + key);
    S.row = path.includes('.') ? path.replace(/^(\w+(?:\[\d+\])?\.[^.]+)\..*$/, '$1') : null;
    refresh();
  }
  function selectedPath() {
    if (!S.row || !S.save) return null;
    if (S.row === '*difficulty') return S.row;
    return /\./.test(S.row) ? S.row : null;
  }
  function refOf(path) {
    if (path === '*difficulty') return null;
    const s = S.save, [, , f, part] = s.parsePath(path);
    let v = s.getPath(path), ref = f.ref;
    if (f.kind === 'int' && !part && !ref) for (const p of f.parts) if (p.kind === 'ref' && p.ref) { ref = p.ref; v = p.get(v); }
    if (part) ref = s.findPart(f, part).ref;
    return ref && v >= 0 && v < s.count(ref) ? `${ref}[${v}]` : null;
  }
  function gotoSelected() { const p = selectedPath(), r = p && refOf(p); if (r) navigate(r); }

  // ---------------------------------------------------------------- dialogs
  let dlgAccept = null;
  function dialog(title, doc, body, buttons) {
    $('dlg-title').textContent = title;
    $('dlg-doc').textContent = doc || '';
    $('dlg-body').replaceChildren(body);
    $('dlg-error').textContent = '';
    $('dlg-buttons').replaceChildren(...buttons);
    if (!$('dlg').open) $('dlg').showModal();
    const first = $('dlg-body').querySelector('input:not([type=checkbox]):not([type=radio]), textarea, select');
    if (first) { first.focus(); if (first.select) first.select(); }
  }
  function closeDialog() { if ($('dlg').open) $('dlg').close(); dlgAccept = null; }
  function okCancel(accept, okText) {
    dlgAccept = accept;
    return [el('button', { type: 'button', text: 'Cancel', onclick: closeDialog }), el('button', { type: 'submit', class: 'primary', text: okText || 'OK' })];
  }
  $('dlgform').addEventListener('submit', ev => {
    ev.preventDefault();
    if (!dlgAccept) { closeDialog(); return; }
    try {
      if (dlgAccept() !== false) closeDialog();
    } catch (e) {
      if (!(e instanceof M.ValueError || e instanceof M.FormatError || e instanceof Error)) throw e;
      $('dlg-error').textContent = e.message;
    }
  });

  // Choices for a number: '12  Natasha' style lines; a typed number or the start of a name.
  function refChoices(ref, enumMap) {
    const out = Array.from(enumMap || [], ([k, v]) => [k, v]);
    if (ref) for (let k = 0; k < S.save.count(ref); k++) out.push([k, S.save.label(ref, k)]);
    return out;
  }
  function parseChoice(t, choices) {
    const n = M.leadingNumber(t);
    if (n !== null) return n;
    const want = t.trim().toLowerCase(), hits = choices.filter(([, name]) => String(name).toLowerCase().startsWith(want));
    if (want && hits.length === 1) return hits[0][0];
    throw new M.ValueError(`"${t}" is not a number${choices.length ? ' or a name in the list' : ''}`);
  }
  let listCounter = 0;
  function comboInput(choices, value, width) {
    const id = 'dl' + ++listCounter;
    const hit = choices.find(([k]) => k === value);
    const input = el('input', { type: 'text', list: id, size: width || 34, value: hit ? `${value}  ${hit[1]}` : String(value) });
    const dl = el('datalist', { id }, choices.map(([k, name]) => el('option', { value: `${k}  ${name}` })));
    return [input, dl];
  }

  function editSelected() {
    const p = S.row;
    if (!p) return;
    if (p.startsWith('rec:')) { S.node = p; refresh(); return; }
    if (p.startsWith('place:')) { navigate(S.placeTargets[p]); return; }
    if (p.startsWith('plan:')) { navigate(S.planTargets[p]); return; }
    if (p.startsWith('words:')) { navigate(S.wordTargets[p]); return; }
    if (p.startsWith('prob:')) { navigate(S.problemTargets[p]); return; }
    if (p.startsWith('case:')) { editCase(); return; }
    if (p === '*difficulty') return editDifficulty();
    editField(p);
  }

  function editDifficulty() {
    const sel = el('select', {}, Array.from(M.DIFFICULTY, ([k, v]) => el('option', { value: k, text: `${k}  ${v}`, selected: k === S.save.b('difficulty') })));
    dialog('Difficulty', 'Sets block.difficulty and block.game_difficulty.', el('div', {}, sel), okCancel(() => {
      const d = Number(sel.value);
      change(s => { s.setPath('block.difficulty', d); s.setPath('block.game_difficulty', d); }, `difficulty = ${M.DIFFICULTY.get(d)}`);
    }));
  }

  function editField(path) {
    const s = S.save, [key, i, f, partName] = s.parsePath(path);
    if (f.kind === 'career') { S.node = 'career_record'; S.row = null; refresh(); return; }
    if (f.readonly) { alert(`${f.name} is ${f.readonly}.`); return; }
    const part = partName ? s.findPart(f, partName) : null;
    const value = s.getPath(path);
    let read;                                            // reads the dialog's value, or throws why not
    const body = el('div');
    if (part) {
      const w = partWidget(part, value, f.read(s.recs[key][i]), key, i);
      body.append(el('div', { class: 'grid' }, w.label, w.input));
      read = w.get;
    } else if (f.kind === 'text') {
      const input = f.size > 64 ? el('textarea', { rows: 8, cols: 64 }) : el('input', { type: 'text', size: Math.max(24, f.size + 4) });
      input.value = value;
      body.append(input, el('div', { class: 'hint', text: `At most ${f.size - 1} letters. Plain ASCII; \\n is a new line, \\xNN any other byte.` }));
      read = () => { M.textEncode(input.value); return input.value; };
    } else if (f.kind === 'raw') {
      const input = el('textarea', { rows: Math.min(12, Math.floor(f.size / 24) + 2), cols: 72 });
      input.value = Array.from(value, x => x.toString(16).padStart(2, '0')).join(' ');
      body.append(input, el('div', { class: 'hint', text: `${f.size} bytes as hex pairs.` }));
      read = () => M.hexBytes(input.value);
    } else if (f.flaglike) {
      read = partsEditor(body, f, value, key, i);
    } else {
      const choices = f.ref || f.enum.size ? refChoices(f.ref, f.enum) : [];
      let input, hint = el('div', { class: 'hint' });
      if (choices.length) { const [inp, dl] = comboInput(choices, value, 40); input = inp; body.append(inp, dl); }
      else { input = el('input', { type: 'text', size: 18, value: f.show === 'hex' ? hex(value, f.size) : String(value) }); body.append(input); }
      const showHint = () => {
        const n = M.leadingNumber(input.value);
        hint.textContent = `${f.lo} to ${f.hi}${choices.length ? '; a number or a name' : '; decimal or 0x hex'}` +
          (n !== null && ['time', 'date', 'char'].includes(f.show) ? '  =  ' + s.meaning(f, n, key, i) : '');
      };
      input.addEventListener('input', showHint);
      showHint();
      body.append(hint);
      read = () => parseChoice(input.value, choices);
    }
    const doc = part ? `${part.name} of ${f.name}. ${part.doc || f.doc}` : f.doc;
    dialog(path, doc, body, okCancel(() => {
      const v = read();
      S.save.copy().setPath(path, v);                    // throws the reason if the game cannot take it
      change(t => t.setPath(path, v), `${path} = ${typeof v === 'string' ? '"' + v + '"' : v instanceof Uint8Array ? v.length + ' bytes' : v}`);
    }));
  }

  // One part's widget: a checkbox, a list (names, records, kinds) or a number.
  function partWidget(p, x, whole, key, i, onChange) {
    const s = S.save;
    const label = el('label', { text: p.name, title: p.doc || '' });
    let input, get, set, reoption = () => {};
    if (p.kind === 'bool') {
      input = el('label', {}, el('input', { type: 'checkbox' }), ' ' + p.name);
      const box = input.firstChild;
      get = () => (box.checked ? 1 : 0);
      set = v => { box.checked = !!v; };
      box.addEventListener('change', () => onChange && onChange(p, get()));
      return { label: el('span'), input, get, set, reoption };
    }
    const options = () => {
      if (p.kind === 'name') return Array.from(s.nameChoices(key, i, p, whole), ([k, v]) => [k, v]);
      if (p.kind === 'enum') return Array.from(p.choices);
      if (p.kind === 'ref') return refChoices(p.ref, null);
      return null;
    };
    const opts = options();
    if (opts && opts.length && p.max <= 255) {
      input = el('select');
      reoption = (wholeNow) => {
        whole = wholeNow;
        const now = options(), keep = input.value;
        const names = new Map(now);
        input.replaceChildren(...Array.from({ length: p.max + 1 }, (_, k) => el('option', { value: k, text: names.has(k) ? `${k}  ${names.get(k)}` : String(k) })));
        input.value = keep;
      };
      reoption(whole);
      get = () => Number(input.value);
      set = v => { input.value = String(v); };
      input.addEventListener('change', () => onChange && onChange(p, get()));
    } else {
      input = el('input', { type: 'number', min: 0, max: p.max, step: 1, style: 'width: 9em' });
      get = () => {
        const n = M.leadingNumber(input.value);
        if (n === null || n < 0 || n > p.max) throw new M.ValueError(`${p.name} takes 0 to ${p.max}`);
        return n;
      };
      set = v => { input.value = String(v); };
      input.addEventListener('input', () => { try { onChange && onChange(p, get()); } catch (e) { /* until it is a number */ } });
    }
    set(x);
    return { label, input, get, set, reoption };
  }

  // Flags and packed numbers: the value in hex, and every part; a part that changes wins, the rest follow
  // (the name of a face shares its bits with the face).
  function partsEditor(body, f, value, key, i) {
    const s = S.save, parts = s.parts(f);
    let current = value;
    const raw = el('input', { type: 'text', size: 14, class: 'mono', value: hex(value, f.size) });
    const face = f.show === 'identity' ? el('div', { class: 'facepreview' }) : null;
    const showFace = () => { if (face) face.replaceChildren(faceCanvas(current, S.view, 3), el('div', { class: 'hint', text: M.personName(current, s.nationality(key, i)) || '' })); };
    const widgets = [];
    const sync = (skip, rawToo) => {
      if (rawToo) raw.value = hex(current, f.size);
      for (const w of widgets) {
        w.reoption(current);
        if (w.p !== skip) w.set(w.p.get(current));
      }
      showFace();
    };
    const onChange = (p, x) => { current = p.put(current, x); sync(p, true); };
    const grid = el('div', { class: 'grid' });
    for (const p of parts) {
      const w = partWidget(p, p.get(value), value, key, i, onChange);
      w.p = p;
      widgets.push(w);
      grid.append(w.label, w.input);
    }
    raw.addEventListener('input', () => {
      const v = M.leadingNumber(raw.value);
      if (v === null || v < f.lo || v > f.hi) return;
      current = v;
      sync(null, false);
    });
    const top = el('div', {}, el('label', {}, 'Value ', raw), el('span', { class: 'hint', text: '  change it here, or below' }));
    const list = el('div', { class: 'parts' }, grid);
    body.append(face ? el('div', { class: 'with-face' }, el('div', {}, top, list), face) : el('div', {}, top, list));
    showFace();
    return () => {
      const v = M.leadingNumber(raw.value);
      if (v === null) throw new M.ValueError('the value is not a number');
      if (v < f.lo || v > f.hi) throw new M.ValueError(`${f.name} takes ${f.lo} to ${f.hi}`);
      for (const w of widgets) if (w.get() !== w.p.get(v)) throw new M.ValueError(`the value and ${w.p.name} below disagree`);
      return v;
    };
  }

  // ---------------------------------------------------------------- the Career of Max
  function setCases(cases, what) { return change(s => s.set('career', 0, 'record', cases), what); }
  function moveCase(k, d) {
    const cases = careerCases();
    if (k === null || !cases || k + d < 0 || k + d >= cases.length) return;
    [cases[k], cases[k + d]] = [cases[k + d], cases[k]];
    if (setCases(cases, `moved case ${k + 1}`) !== false) selectRow('case:' + (k + d));
  }
  function caseDialog(c, k, done) {
    const field = (label, v, extra) => { const input = el('input', Object.assign({ type: 'number', value: v, style: 'width: 8em' }, extra || {})); return [el('label', { text: label }), input]; };
    const ms = field('Mission set (0-15)', c.mission_set, { min: 0, max: 15 }), plot = field('Plot (0-2; set 0: 0)', c.plot, { min: 0, max: 2 });
    const arrests = field('Arrests (0-15)', c.arrests, { min: 0, max: 15 }), ep = field('EP', c.ep, { min: -32768, max: 32767 });
    const mm = el('select', {}, M.MASTERMINDS.map((m, j) => el('option', { value: j, text: `${j}  ${M.mastermindLabel(j)}`, selected: j === c.mastermind })));
    const crime = el('input', { type: 'checkbox' }); crime.checked = c.crime_happened;
    const caught = el('input', { type: 'checkbox' }); caught.checked = c.caught;
    const rest = field('Other flag bits (0x30)', c.flags & 0x30, { min: 0, max: 48, step: 16 });
    const grid = el('div', { class: 'grid' }, ...ms, ...plot, ...arrests, ...ep, el('label', { text: 'MasterMind (if caught)' }), mm, ...rest,
      el('span'), el('label', {}, crime, ' The crime happened'), el('span'), el('label', {}, caught, ' MasterMind caught'));
    dialog(`Case #${k + 1}, ${M.MONTHS[k % 12]} ${1990 + Math.floor(k / 12)}`, 'One case of the Career of Max.', grid, okCancel(() => {
      const num = (inp, name) => { const n = M.leadingNumber(inp.value); if (n === null) throw new M.ValueError(name + ' takes a number'); return n; };
      const r = num(rest[1], 'the other flag bits');
      if (r & ~0x30) throw new M.ValueError('the other flag bits are 0x10 and 0x20');
      const flags = num(arrests[1], 'arrests') | r | (crime.checked ? 0x40 : 0) | (caught.checked ? 0x80 : 0);
      if (num(arrests[1], 'arrests') > 15 || num(arrests[1], 'arrests') < 0) throw new M.ValueError('arrests takes 0 to 15');
      const nc = new M.CareerCase(num(ms[1], 'the mission set'), num(plot[1], 'the plot'), flags, num(ep[1], 'EP'), Number(mm.value));
      nc.encode();
      const why = M.caseProblem(nc);
      if (why) throw new M.ValueError(why);
      done(nc);
    }));
  }
  function addCase() {
    const cases = careerCases();
    if (cases === null) return;
    const last = cases[cases.length - 1] || new M.CareerCase();
    caseDialog(new M.CareerCase(last.mission_set, last.plot, 0, 0, 0), cases.length, c => {
      if (setCases(cases.concat([c]), `added case ${cases.length + 1}`) !== false) selectRow('case:' + cases.length);
    });
  }
  function editCase() {
    const k = S.row && S.row.startsWith('case:') ? Number(S.row.slice(5)) : null, cases = careerCases();
    if (k === null || !cases) return;
    caseDialog(cases[k], k, c => { cases[k] = c; setCases(cases, `changed case ${k + 1}`); });
  }

  // ---------------------------------------------------------------- lists: references, compare
  function resultList(title, cols, rows, onOpen, empty, action) {
    const table = el('table', {}, el('thead', {}, el('tr', {}, (action ? [''] : []).concat(cols).map(c => el('th', { text: c })))));
    const tb = el('tbody');
    const boxes = [];
    rows.forEach(r => {
      const box = action ? el('input', { type: 'checkbox' }) : null;
      if (box) boxes.push([box, r]);
      tb.append(el('tr', {}, box ? el('td', { onclick: e => e.stopPropagation() }, box) : null,
        r.map((c, k) => el('td', { class: cols[k] === 'Level' ? (c === 'error' ? 'err' : 'warn') : '', text: c, onclick: () => { closeDialog(); onOpen(r); } }))));
    });
    table.append(tb);
    const body = rows.length ? el('div', { class: 'list' }, table) : el('p', { text: empty });
    const buttons = [el('button', { type: 'button', text: 'Close', onclick: closeDialog })];
    if (action && rows.length) {
      buttons.unshift(el('button', { type: 'button', class: 'left', text: 'Select all', onclick: () => boxes.forEach(([b]) => { b.checked = true; }) }),
        el('button', { type: 'button', text: action[0], onclick: () => { const sel = boxes.filter(([b]) => b.checked).map(([, r]) => r); if (sel.length) { closeDialog(); action[1](sel); } } }));
    }
    dlgAccept = null;
    dialog(title, rows.length ? 'Click a row to go there.' : '', body, buttons);
  }
  function showRefs(key, i) {
    const refs = S.save.references(key, i);
    resultList(`What refers to ${key} ${i}`, ['Field'], refs.map(p => [p]), r => navigate(r[0]), 'Nothing refers to it.');
  }
  async function compareWith(file) {
    let other;
    try { other = new M.Save(await readFile(file)); } catch (e) { alert(`${file.name}: ${e.message}`); return; }
    const diffs = S.save.diff(other);
    resultList(`Compared with ${file.name}: ${plural(diffs.length, 'difference')}`, ['Field', 'This save', file.name], diffs,
      r => navigate(r[0]), 'The two saves hold the same game.', ['Take the other value', sel => {
        const fields = sel.map(r => r[0]).filter(p => p.includes('.'));
        change(s => {
          for (const p of fields) {
            const [key, i, f] = s.parsePath(p);
            if (!f.readonly) s.set(key, i, f.name, f.read(other.recs[key][i]));
          }
        }, `took ${plural(fields.length, 'value')} from ${file.name}`);
      }]);
  }

  function showHelp() {
    dlgAccept = null;
    dialog('Help', '', el('div', {},
      el('p', { text: 'Open a saved game (CV0.SVE to CV3.SVE from the game\'s folder), change what you like, then Save: your browser downloads the edited file under the same name. Put it back in the game\'s folder; keep a copy of the old one if you may want it back.' }),
      el('p', { text: 'On the left: the Overview (the values most often changed, after anything the game could not handle), the City menus, the case (what has happened, then what comes next), the case state, the career with its record and the 26 MasterMinds, then every section of the file in file order; Sites shows the people with their faces. Click a row to see what it means below; a double click edits it. Go to opens the record a field names; What refers here lists what points at a record.' }),
      el('p', { text: 'Save first looks for what the game could not handle and names it, so you can go back and fix it; the Overview lists it too. Compare lists the fields that differ from another save and can take its values.' }),
      el('p', { text: 'Game files…: choose files from the game\'s folder. FACES.PIC and FACESF.PIC: the page draws each face from them the way the game does, as a file photo or as seen watching a building (the game\'s view with animations off). FINAL.EXE, GAME.EXE, TEXT.DTA and CLUES.TXT: the game\'s own words, for what has happened in the case (the debrief\'s chronology) and the clues as the CIA reads them; changed files show as changed. The browser keeps them; nothing leaves your computer.' })),
    [el('button', { type: 'button', class: 'primary', text: 'Close', onclick: closeDialog })]);
  }

  // ---------------------------------------------------------------- events
  $('b-open').onclick = $('w-open').onclick = () => $('f-open').click();
  $('f-open').onchange = e => { if (e.target.files[0]) openFile(e.target.files[0]); e.target.value = ''; };
  $('b-save').onclick = saveFile;
  $('b-compare').onclick = () => $('f-compare').click();
  $('f-compare').onchange = e => { if (e.target.files[0]) compareWith(e.target.files[0]); e.target.value = ''; };
  $('b-faces').onclick = () => $('f-faces').click();
  $('f-faces').onchange = e => { if (e.target.files.length) chooseGameFiles(e.target.files); e.target.value = ''; };
  $('b-help').onclick = showHelp;
  for (const r of document.querySelectorAll('input[name=view]'))
    r.addEventListener('change', () => { S.view = r.value; store.set('cvsave.view', r.value); if (S.save) refresh(); });

  $('tree').addEventListener('click', e => {
    const row = e.target.closest('[data-node]');
    if (!row) return;
    const node = row.dataset.node;
    if (e.target.dataset.twisty || (node.startsWith('sec:') && S.node === node)) {
      if (S.open.has(node)) S.open.delete(node); else S.open.add(node);
    } else if (node.startsWith('sec:')) S.open.add(node);
    if (S.node !== node) { S.node = node; S.row = null; }
    refresh();
  });
  $('table').addEventListener('click', e => {
    const card = e.target.closest('[data-node], [data-mm]');
    if (card && card.dataset.node) { navigate(card.dataset.node.replace(/^rec:(\w+):(\d+)$/, '$1[$2]')); return; }
    if (card && card.dataset.mm !== undefined) {
      const k = Number(card.dataset.mm), caught = S.save.get('career', 0, 'mm_caught'), on = Math.floor(caught / 2 ** k) % 2 === 1;
      change(s => s.setPath('career.mm_caught', on ? caught - 2 ** k : caught + 2 ** k), `MasterMind ${k} ${on ? 'free' : 'arrested'}`);
      return;
    }
    const tr = e.target.closest('tr.row');
    if (tr) selectRow(tr.dataset.id);
  });
  $('table').addEventListener('dblclick', e => { const tr = e.target.closest('tr.row'); if (tr) { selectRow(tr.dataset.id); editSelected(); } });

  window.addEventListener('beforeunload', e => { if (dirty()) { e.preventDefault(); e.returnValue = ''; } });

  // Dropping files: a save opens; the others are taken as with Game files….
  document.addEventListener('dragover', e => { e.preventDefault(); document.body.classList.add('over'); });
  document.addEventListener('dragleave', e => { if (!e.relatedTarget) document.body.classList.remove('over'); });
  document.addEventListener('drop', e => {
    e.preventDefault();
    document.body.classList.remove('over');
    const files = Array.from(e.dataTransfer.files);
    const save = files.find(f => /\.sve$/i.test(f.name)), others = files.filter(f => f !== save);
    if (others.length) chooseGameFiles(others);
    if (save) openFile(save);
  });

  // ---------------------------------------------------------------- start
  const view = store.get('cvsave.view');
  if (view === 'photo' || view === 'watch') { S.view = view; document.querySelector(`input[name=view][value=${view}]`).checked = true; }
  loadStoredFaces();
  loadStoredWords();
  window.cvsaveEditor = { state: S, openBytes: (bytes, name) => openFile(new File([bytes], name)) };   // for tests
})();
