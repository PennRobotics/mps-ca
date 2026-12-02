// Runs a list of edits on a saved game with the web editor's model (web/model.js) and prints what it
// sees: the bytes, the JSON, Check, the labels and every field's shown value and meaning.
// tests/unit/cvsave_test.py runs the same edits with tools/cvsave.py and compares the two.
// usage: node tests/web/model_check.js PLAN.json   (PLAN: {"save": base64, "other": base64?, "ops": [...],
//                                                     "game": {"FINAL.EXE": base64, ...}?})
'use strict';
const fs = require('fs');
const path = require('path');
const M = require(path.join(__dirname, '..', '..', 'web', 'model.js'));

const plan = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
const b64 = b => Buffer.from(b).toString('base64');
const s = new M.Save(Buffer.from(plan.save, 'base64'));
const errors = [];
for (const [op, ...args] of plan.ops) {
  try {
    if (op === 'set_path') s.setPath(args[0], args[1]);
    else if (op === 'add_participant') s.addParticipant();
    else if (op === 'remove_participant') s.removeParticipant();
    else if (op === 'add_event') s.addEvent();
    else if (op === 'remove_event') s.removeEvent();
    else if (op === 'apply_json') s.applyJSON(args[0]);
    else if (op === 'set_cases') s.set('career', 0, 'record', args[0].map(c => new M.CareerCase(...c)));
    else if (op === 'set_raw') s.set(args[0], args[1], args[2], Buffer.from(args[3], 'hex'));
    else if (op === 'poke') s.recs[args[0]][args[1]].set(Buffer.from(args[3], 'hex'), args[2]);
    else throw new Error('no op ' + op);
    errors.push(null);
  } catch (e) {
    if (!(e instanceof M.ValueError || e instanceof M.FormatError)) throw e;
    errors.push(e.message);
  }
}
const out = { bytes: b64(s.toBytes()), errors, json: s.toJSON(), check: s.check().map(p => [p.level, p.path, p.text]),
  rows: [], labels: {}, parts: [], refs: [] };
for (const sec of M.SECTIONS) {
  out.labels[sec.key] = [];
  for (let i = 0; i < s.count(sec.key); i++) {
    out.labels[sec.key].push(s.label(sec.key, i));
    for (const f of sec.fields) {
      const v = f.read(s.recs[sec.key][i]);
      out.rows.push([s.path(sec.key, i, f.name), s.show(f, v), s.meaning(f, v, sec.key, i)]);
      if (f.kind === 'int' && f.flaglike && i < 4)
        out.parts.push([s.path(sec.key, i, f.name), s.parts(f).map(p => [p.name, p.get(v)])]);
    }
  }
}
for (const key of ['participant', 'site', 'org', 'city', 'event'])
  for (let i = 0; i < Math.min(s.count(key), 24); i++) out.refs.push([key, i, s.references(key, i)]);
out.places = s.placeRows();
out.plan = s.planRows();
for (let c = 0; c < s.count('city'); c++) out.places.push(s.cityMenu(c));
for (const o of [1, 4, 12]) for (let c = 0; c < 16; c++) out.places.push([c, o, s.presence(c, o)]);
for (const o of [1, 6, 12]) out.places.push(s.placeRows(o));
if (plan.other) out.diff = s.diff(new M.Save(Buffer.from(plan.other, 'base64')));
if (plan.game) {
  const files = new M.GameFiles();
  for (const name of Object.keys(plan.game).sort()) files.add(name, new Uint8Array(Buffer.from(plan.game[name], 'base64')));
  out.files = { final: files.final, game: files.game, problems: files.problems };
  out.timeline = s.timeline(files);
  out.clues = s.clueRows(files);
}
process.stdout.write(JSON.stringify(out));
