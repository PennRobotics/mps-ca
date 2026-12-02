#!/usr/bin/env python3
"""tools/cvsave.py without its window: the layout, reading and writing every
field, JSON, the lists that change length, the career record, Check and the
command line, the city menus and the plan view. It uses the save the original
made in DOSBox (tests/frontend/data/dosbox_cv0.sve); with the game folder
(cvsave_test.py [GAMEDIR], as make check runs it) it also tries the plan view
on the 13 crimes of CRIMEn.DTA.
tests/emu/cvsave_orig.py has the original programs load edited saves."""
import base64
import contextlib
import io
import json
import random
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import cvsave as cv  # noqa: E402

SAVE = os.path.join(ROOT, 'tests', 'frontend', 'data', 'dosbox_cv0.sve')
DATA = open(SAVE, 'rb').read()
tests = []


def test(fn):
    tests.append(fn)
    return fn


def refused(fn, *args):
    try:
        fn(*args)
    except (ValueError, cv.FormatError):
        return True
    return False


def changed(a, b):
    return [i for i in range(min(len(a), len(b))) if a[i] != b[i]]


def cli(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = cv.main(list(argv))
    return code, out.getvalue()


@test
def layout():
    s = cv.Save(DATA)
    assert len(DATA) == cv.save_size(11, 18) == 11152
    assert cv.save_size(12, 19) == 11152 + 0x36 + 0x2C
    assert s.count('participant') == s.count('intel') == 11 and s.count('event') == 18
    for path, off in [('block.options', 0x14), ('block.difficulty', 0x2A), ('block.nparticipants', 0x2E),
                      ('block.skills', 0x3E), ('block.game_difficulty', 0x40), ('block.overlay_seg[0]', 0x50),
                      ('career.mission_set', 0x3F0), ('participant[3].site', 0x70E), ('site[9].org', 0x10D8),
                      ('activity.org[15]', len(DATA) - 2)]:
        key, i, f, _ = s.parse_path(path)
        assert s.file_offset(key, i, f) == off, (path, hex(s.file_offset(key, i, f)), hex(off))
    assert s.b('nparticipants') == 11 and s.get_path('career.saved_city') == 'Washington'
    assert refused(cv.Save, DATA[:-1]) and refused(cv.Save, DATA + b'\0') and refused(cv.Save, b'')


@test
def round_trip():
    s = cv.Save(DATA)
    assert s.to_bytes() == DATA and s.copy().to_bytes() == DATA


@test
def every_field_and_part_writes_back():
    s = cv.Save(DATA)
    for sec in cv.SECTIONS:
        for i in range(s.count(sec.key)):
            for f in sec.rec.fields:
                if not f.readonly:
                    s.set(sec.key, i, f.name, s.get(sec.key, i, f.name))
                if f.kind == 'int' and i < 3:
                    for p in s.parts(f):
                        path = s.path(sec.key, i, f.name, p.name)
                        if not f.readonly:
                            s.set_path(path, s.get_path(path))
    assert s.to_bytes() == DATA, [hex(i) for i in changed(s.to_bytes(), DATA)[:8]]


@test
def edits_touch_only_their_bytes():
    s = cv.Save(DATA)
    s.set_path('block.skills.cryptography', 3)
    s.set_path('block.options.woman', False)
    s.set_path('career.code_name', 'Natasha')
    s.set_path('site[9].alert', -1)
    s.set_path('activity.city[1]', 7)
    s.set_path('log[0].seen.name', True)
    assert s.get_path('block.skills.cryptography') == 3 and s.get_path('block.options.woman') == 0
    paths = [p for p, _, _ in s.diff(cv.Save(DATA))]
    assert paths == ['block.options', 'block.skills', 'career.code_name', 'site[9].alert', 'log[0].seen',
                     'activity.city[1]'], paths
    allowed = set()
    for path in paths:
        key, i, f, _ = s.parse_path(path)
        allowed |= set(range(s.file_offset(key, i, f), s.file_offset(key, i, f) + f.size))
    assert set(changed(s.to_bytes(), DATA)) <= allowed
    name = s.parse_path('career.code_name')[2]
    at = s.file_offset('career', 0, name)
    assert s.to_bytes()[at:at + name.size] == b'Natasha' + bytes(9)


@test
def refusals_change_nothing():
    s = cv.Save(DATA)
    for path, value in [('career.rank', 99999), ('career.rank', '7'), ('block.nparticipants', 12),
                        ('career.code_name', 'x' * 16), ('career.code_name', 'Nataša'),
                        ('career.code_name', 'a\\'), ('career.code_name', 'a\\x00'), ('block.skills.combat', 4),
                        ('block.nosuch', 1), ('nosuch.field', 1), ('site[64].alert', 0), ('block.skills.nosuch', 1),
                        ('event[18].phase', 0), ('item[0].icon', 256), ('item[0].holder', 128),
                        ('building[0].rooms_known', -1)]:
        assert refused(s.set_path, path, value), (path, value)
    assert s.to_bytes() == DATA
    s.set_path('career.code_name', 'x' * 15)
    s.set_path('career.code_name', 'A\\x8e\\\\n')
    assert s.get_path('career.code_name') == 'A\\x8e\\\\n'
    at = s.file_offset('career', 0, s.parse_path('career.code_name')[2])
    assert s.to_bytes()[at:at + 5] == b'A\x8e\\n\0'


@test
def json_round_trip():
    s = cv.Save(DATA)
    obj = json.loads(json.dumps(s.to_json()))
    t = cv.Save(DATA)
    t.apply_json(obj)
    assert t.to_bytes() == DATA
    t.apply_json({'career': {'code_name': 'Natasha', 'rank': 7}})
    assert [p for p, _, _ in t.diff(s)] == ['career.rank', 'career.code_name']
    obj['participant'].append(dict(obj['participant'][-1], role='Spare'))
    obj['intel'].append(obj['intel'][-1])
    obj['block'].pop('nparticipants')
    t = cv.Save(DATA)
    t.apply_json(obj)
    assert t.count('participant') == 12 and t.b('nparticipants') == 12
    assert len(t.to_bytes()) == cv.save_size(12, 18) and cv.Save(t.to_bytes()).get_path('participant[11].role') == 'Spare'
    for bad in [{'nosuch': {}}, {'career': {'nosuch': 1}}, {'career': {'rank': 'x'}}, {'block': {'nparticipants': 3}},
                {'site': [{}]}, {'career': []}, {'participant': [{}] * 3, 'intel': [{}] * 2}]:
        assert refused(cv.Save(DATA).apply_json, bad), bad


@test
def lists_change_length():
    s = cv.Save(DATA)
    s.add_participant()
    assert s.count('participant') == s.count('intel') == 12 == s.b('nparticipants')
    assert s.get_path('participant[11].role') == 'New participant' and s.get_path('intel[11].first_phase') == -1
    at = s.add_event()
    assert at == 17 and s.get_path('event[18].participant') == -1 and s.get_path('event[17].phase') == 999
    assert s.get_path('event[17].step') == 1 + max(s.get_path('event[%d].step' % i) for i in range(17))
    b = s.to_bytes()
    assert len(b) == cv.save_size(12, 19) and cv.Save(b).to_bytes() == b
    assert not [p for p in cv.Save(b).check() if p.level == 'error']
    s.set_path('event[0].participant', 11)
    assert 'event[0].participant' in s.references('participant', 11) and refused(s.remove_participant)
    s.set_path('event[0].participant', cv.Save(DATA).get_path('event[0].participant'))
    s.set_path('log[0].type', 0)
    s.set_path('log[0].arg', 17)
    assert 'log[0].arg' in s.references('event', 17) and refused(s.remove_event)
    s.set_path('log[0].type', cv.Save(DATA).get_path('log[0].type'))
    s.set_path('log[0].arg', cv.Save(DATA).get_path('log[0].arg'))
    s.remove_event()
    s.remove_participant()
    assert s.to_bytes() == DATA
    full = cv.Save(DATA)
    while full.count('participant') < cv.MAX_PARTICIPANTS:
        full.add_participant()
    assert refused(full.add_participant)


@test
def career_record():
    cases = [cv.CareerCase(11, 1, 0x83, 420, 5), cv.CareerCase(3, 2, 0x41, -10)]
    old = bytes(range(256)) * 2
    body = cv.career_encode(cases, old)
    assert body[:10] == bytes([0xB1, 0x83, 0x01, 0xA4, 5, 0x32, 0x41, 0xFF, 0xF6, 0xFF]) and body[10:] == old[10:]
    got, end = cv.career_decode(body)
    assert end == 9 and [c.as_dict() for c in got] == [c.as_dict() for c in cases]
    assert got[0].arrests == 3 and got[0].caught and not got[0].crime_happened and got[1].crime_happened
    assert cv.career_decode(cv.career_encode([cv.CareerCase(1, 1, 0x80, 0, 1)] * 101, old))[1] == 505
    assert refused(cv.career_encode, [cv.CareerCase(1, 1, 0x80, 0, 1)] * 102, old)
    for bad in [cv.CareerCase(15, 15), cv.CareerCase(16, 0), cv.CareerCase(0, 0, 0x100), cv.CareerCase(0, 0, 0, 40000)]:
        assert refused(bad.encode)
    assert refused(cv.career_decode, bytes(512)) and refused(cv.career_decode, b'\x11\x80\0\0')
    s = cv.Save(DATA)
    assert cv.career_decode(s.get('career', 0, 'record')) == ([], 0)
    s.set('career', 0, 'record', cases)
    assert [c.as_dict() for c in cv.career_decode(s.get('career', 0, 'record'))[0]] == [c.as_dict() for c in cases]
    assert [p for p, _, _ in s.diff(cv.Save(DATA))] == ['career.record']
    assert cases[0].describe(13).startswith('Case #14, February 1991: mission set 11, plot 1, 3 arrests')
    assert cv.case_problem(cases[0]) is None and cv.case_problem(cv.CareerCase(0, 0)) is None
    for bad in [cv.CareerCase(0, 1), cv.CareerCase(4, 3), cv.CareerCase(4, 1, 0x80, 0, 26)]:
        assert cv.case_problem(bad), bad.as_dict()
    assert cv.case_problem(cv.CareerCase(4, 1, 0x00, 0, 26)) is None     # not caught: the byte is not there


@test
def check_finds_problems():
    s = cv.Save(DATA)
    assert s.check() == []
    for path, value, where, level in [
            ('event[17].participant', 0, 'event', 'error'),
            ('event[3].participant', -1, 'event[3].participant', 'error'),
            ('participant[0].site', 64, 'participant[0].site', 'error'),
            ('participant[0].site', 1, 'participant[0].site', 'warning'),
            ('block.game_difficulty', 3, 'block.game_difficulty', 'warning'),
            ('block.difficulty', 4, 'block.difficulty', 'error'),
            ('block.nlog', 129, 'block.nlog', 'error'),
            ('career.mission_set', 16, 'career.mission_set', 'error'),
            ('event[0].kind', 0x200 | 20, 'event[0].kind.other participant', 'error'),
            ('career.record', b'\x11\x00\x00\x00' * 128, 'career.record', 'error')]:
        t = cv.Save(DATA)
        if path == 'career.record':
            t.set('career', 0, 'record', value)
        else:
            t.set_path(path, value)
        probs = t.check()
        assert any(p.path == where and p.level == level for p in probs), (path, probs)
    t = cv.Save(DATA)
    t.set('career', 0, 'record', [cv.CareerCase(2, 1), cv.CareerCase(2, 4)])
    assert [(p.level, p.text) for p in t.check()] == [('error', 'case 2: mission set 2 has no plot 4 (a set has plots 0-2)')]
    for cases, end in [([cv.CareerCase(1, 1, 0x80, 0, 1)] * 99 + [cv.CareerCase(1, 1)] * 3, 0x1FB),
                       (b'\x11\0\0\0' * 127 + b'\xff\0\0\0', 0x1FC)]:
        t.set('career', 0, 'record', cases)
        assert [p.level for p in t.check()] == ['warning'] and 'byte %d' % end in t.check()[0].text
    t = cv.Save(DATA)
    t.set_path('career.mission_set', 0)
    assert [p.path for p in t.check()] == ['career.plot']
    t = cv.Save(DATA)
    t.set_path('block.game_difficulty', 3)
    t.set_path('block.options.saved between cases', 1)
    assert t.check() == []                          # FINAL makes the next case: GAME's copy does not matter
    name = t.parse_path('career.code_name')[2]
    t.recs['career'][0][name.off:name.off + name.size] = b'x' * name.size
    assert [p.path for p in t.check()] == ['career.code_name']


@test
def command_line():
    code, out = cli('--check', SAVE)
    assert code == 0 and out == '0 problems\n'
    code, out = cli('--json', SAVE)
    assert code == 0 and json.loads(out) == json.loads(json.dumps(cv.Save(DATA).to_json()))
    code, out = cli('--diff', SAVE, SAVE)
    assert code == 0 and out == ''
    code, out = cli('--fields')
    assert code == 0 and out == cv.field_table_markdown()
    with contextlib.redirect_stderr(io.StringIO()):
        assert cli('--check', os.path.join(ROOT, 'README.md'))[0] == 1
        assert cli('--nosuch')[0] == 2


@test
def docs_up_to_date():
    path = os.path.join(ROOT, 'docs', 'SAVE_FORMAT.md')
    assert open(path).read() == cv.field_table_markdown(), \
        'docs/SAVE_FORMAT.md is out of date: python3 tools/cvsave.py --fields > docs/SAVE_FORMAT.md'
    path = os.path.join(ROOT, 'web', 'format.js')
    assert open(path).read() == cv.schema_js(), \
        'web/format.js is out of date: python3 tools/cvsave.py --schema > web/format.js'


@test
def names_and_faces():
    s = cv.Save(DATA)
    assert len(cv.FIRST_NAMES) == 128 and len(cv.SURNAMES) == 64 and len(cv.MASTERMINDS) == 26
    assert s.label('site', 0) == 'Bobbie Merrick, Red Battalion, Tehran (MasterMind)'
    assert cv.person_name(0x2F86, 8) == 'Bobbie Merrick' and cv.person_name(0x2F87, 8) == 'Bob Merrick'
    assert cv.person_name(0x2F86, 25) is None and cv.person_name(0x2F86, None) is None
    for org, name, ident, clothes, nat in cv.MASTERMINDS:
        assert cv.person_name(ident, nat) == name and 0 <= clothes <= 3, name
    assert cv.MASTERMINDS[s.get_path('career.mm_number')][2] == s.get_path('career.mm_identity')
    f = s.parse_path('site[0].identity')[2]
    assert [p.name for p in s.parts(f)] == ['first name', 'surname', 'man', 'head', 'colouring', 'mouth', 'nose',
                                            'eyes', 'hair']
    assert s.name_choices('site', 0, s.find_part(f, 'surname'), 0)[12] == 'Merrick'
    assert s.name_choices('site', 0, s.find_part(f, 'first name'), 1)[3] == 'Bob'
    s.set_path('site[0].identity.first name', 8)
    assert s.get_path('site[0].identity') == 0x2F90 and s.label('site', 0).startswith('Deirdre Merrick')
    assert s.meaning(f, 0x2F90, 'site', 0) == 'Deirdre Merrick: woman, blond; head 0, mouth 1, nose 7, eyes 3, hair 1'
    assert s.find_part(s.parse_path('participant[0].flags')[2], 'a woman').shift == 9
    assert s.parts(s.parse_path('career.mm_caught')[2])[20].name == '20 Bobbie Merrick (Red Battalion)'


@test
def city_menus():
    """What the "Do you go to ..." menus show, as the original GAME showed them for this save (resumed in
    Washington, and with block.city set to Athens and to Khartoum)."""
    s = cv.Save(DATA)
    menu = lambda c: [t for t, o, k, i in s.city_menu(c)]
    assert menu(1) == ['CIA office', 'MI6 office', 'Mossad active cel', 'PFO agent', 'Mercenaries agent']
    assert menu(2) == ['CIA office', 'MI6 office', 'Mossad office', 'PFO active cel', 'Muslim Jihad agent',
                       'Mercenaries office', 'Red Battalion hideout', 'Iraqi SP active cel', 'Libyan Emb. agent',
                       'ObensGrabbe 19']
    assert menu(8) == ['CIA office', 'MI6 office', 'KGB office', 'Stassi office', 'Holmley Park 16']
    assert s.city_menu(8)[-1] == ('Holmley Park 16', 7, None, 3)           # the PRC's; Max has not been there
    rows = [r for r in s.place_rows() if r[5].startswith('clue')]
    assert rows == [('Athens', 'ObensGrabbe 19', 'Red September', 'none yet: not visited',
                     'clue 0: where 3 Researcher works', 'clue[0]'),
                    ('Khartoum', 'Holmley Park 16', 'PRC', 'none yet: not visited',
                     'clue 3: where 1 Alarm Specialist works', 'clue[3]')], rows
    assert [cv.activity_text(v) for v in (0x0252, 0x070D, 0x0527, 0x0627, 0xFFFF, 0x0900)] == [
        'ObensGrabbe 19', 'Swiss Passport #14', '$4000', '$40000', None, None]
    s.set_path('building[16].flags', 8)
    assert menu(0)[0] == 'unknown building' and s.label('building', 16) == 'CIA in Amman (to Max: unknown building)'
    s.set_path('building[16].flags', 0)
    assert 'CIA office' not in menu(0) and s.label('building', 16).endswith('(forgotten: not on the map)')
    s.set_path('org[2].presence_div', 0)
    assert s.presence(0, 2) is None and menu(0)[0] == 'MI6'


@test
def crimes_and_places():
    """The crime's name, and an organisation's places (the button on an organisation)."""
    s = cv.Save(DATA)
    f = s.parse_path('block.crime')[2]
    assert s.meaning(f, 4) == cv.CRIMES[4] and len(cv.CRIMES) == 13
    assert s.place_rows(12) == [('Athens', 'Red Battalion hideout', 'Red Battalion', 'building 75', 'owner known',
                                 'building[75]'),
                                ('Beirut', 'Red Battalion agent', 'Red Battalion', 'building 74', 'owner known',
                                 'building[74]')]
    assert [r[1] for r in s.place_rows(7)] == ['PRC agent', 'Holmley Park 16', 'PRC agent']   # one from a clue
    assert sum(len(s.place_rows(o)) for o in range(16)) == len(s.place_rows())


def plan(*ops):
    s = cv.Save(DATA)
    for path, v in ops:
        s.set_path(path, v)
    rows = s.plan_rows()
    return s, {r[2].split(' ')[0]: r[5] for r in rows if r[0] == 'event'}, \
        {r[1]: (r[4], r[5]) for r in rows if r[0] == 'participant'}, rows


@test
def plan_guide():
    """The plan view follows GAME's rules (10F7:92B9, 10F7:8755), in the cases worked out by hand."""
    s, ev, who, rows = plan()
    assert rows[0][2] == 'ready: #3, #8' and ev['#3'].startswith('ready') and ev['#10'] == \
        'waits for 3 Researcher (#8 first)'
    assert who['0 Organizer'][1].startswith('nothing left to do: may hide')
    arrested = {r[6]: r[5] for r in rows if r[0] == 'ifarrested'}
    assert arrested['participant[4]'].startswith('9 events could never happen (#4, #9, #10,') and \
        arrested['participant[4]'].endswith('the crime could not happen any more')
    assert arrested['participant[0]'] == 'no other event depends on them; the crime could still happen'
    moves = [r[2] for r in rows if r[0] == 'move']
    assert moves[:3] == ['#8 3 Researcher: Stole Blueprints', '#10 4 Thief: Met with Researcher', '#12 4 Thief: Theft']
    # the Thief in jail: the rest of the plot is lost, and so is a meeting that would go ahead without him
    s, ev, who, rows = plan(('site[17].alert', -1), ('event[14].kind', 0x1904), ('block.nlog', 9))
    assert ev['#10'] == 'never: in jail' and ev['#14'] == 'never: 4 Thief is in jail' and \
        ev['#16'].startswith('never: waits for 5 Courier')
    assert rows[0][2] == 'ready: #3, #8' and who['5 Courier'][1].startswith('none of their events can happen')
    s, ev, who, rows = plan(('site[17].alert', -1), ('block.nlog', 9), ('event[3].phase', 5), ('event[8].phase', 7))
    assert rows[0][2] == 'nothing can happen' and rows[0][5].startswith('stuck: free participants go into hiding')
    assert who['1 Alarm Specialist'][1] == 'nothing can happen next: may hide'
    # in hiding before a solo event: nothing brings her out, and the plot is lost
    s, ev, who, rows = plan(('site[12].alert', -2), ('block.nlog', 12))
    assert ev['#8'] == 'never: in hiding, and nothing brings them out' and ev['#16'].startswith('never')
    assert who['3 Researcher'] == ('in hiding', 'hidden for good: none of their events can happen')
    # ... unless a meeting goes ahead without her: the Thief's check brings her out, then waits for #8 after all
    s, ev, who, rows = plan(('site[12].alert', -2), ('event[10].kind', 0x1803), ('block.nlog', 12))
    assert who['3 Researcher'][1] == 'comes out of hiding at the next half-day' and ev['#8'].startswith('ready')
    assert ev['#10'] == 'waits for 3 Researcher (#8 first)' and rows[0][2] == 'ready: #3, #8; out of hiding: 3 Researcher'
    # GAME hangs when that is the only event it counted (10F7:8755 picks events until one is ready): here
    # nothing else can happen while the log has under 6 entries
    s, ev, who, rows = plan(('site[12].alert', -2), ('event[10].kind', 0x1803), ('block.nlog', 5))
    assert rows[0][2] == 'nothing can happen; out of hiding: 3 Researcher' and rows[0][5].startswith('GAME hangs')
    assert [p.path for p in s.check() if p.text.startswith('GAME hangs')] == ['event']
    s.set_path('block.options', s.b('options') | 0x40)
    assert not [p for p in s.check() if p.text.startswith('GAME hangs')] and \
        s.plan_rows()[0][5].startswith('saved between cases')
    # a double agent leaves out weighted solo events, but the other side of a meeting still makes it happen
    s, ev, who, rows = plan(('site[17].alert', -3))
    assert ev['#12'] == 'never: a double agent does not do this' and ev['#16'].startswith('never')
    s, ev, who, rows = plan(('site[52].alert', -3), ('event[4].weight', 2))
    assert not ev['#4'].startswith('never')                  # the Thief's #11 brings it about
    # a prisoner at difficulty 2 (8 red herrings: the plot is participants 0-2 here): a jailbreak may come, once
    s, ev, who, rows = plan(('block.game_difficulty', 2), ('site[52].alert', -1))
    assert who['1 Alarm Specialist'][1] == 'in jail; a jailbreak may come when an event that needs them comes due'
    assert '4 Thief' not in who and rows[-1][0] != 'herrings' and \
        [r for r in rows if r[0] == 'herrings'][0][2] == 'participants 3-10'
    s, ev, who, rows = plan(('block.game_difficulty', 2), ('site[52].alert', -1), ('site[52].known', 0x40))
    assert who['1 Alarm Specialist'][1] == 'in jail'


def simulate(s, rng, ticks=600):
    """GAME's half-day (10F7:8755) without Max, on a copy: events happen, people hide and come out (no
    jailbreaks; a log entry a half-day stands in for Max's doings). Returns the events that happened, the sites
    that came out of hiding and the half-day GAME hung at (counted from 0), if it did."""
    E, real, diff = s.count('event'), s.plot_size(), s.b('game_difficulty')
    alert, happened, came_out = s.alerts(), set(), set()
    before_events = {i for i in range(E) if 0 <= s.get('event', i, 'phase') != 999}
    ev = lambda e, f: s.get('event', e, f)
    site = lambda P: s.get('participant', P, 'site')
    log = lambda k: s.set_path('block.nlog', min(128, s.b('nlog') + k))
    for now in range(1000, 1000 + ticks):
        log(1)
        hidden = [k for k, a in enumerate(alert) if a == -2]
        ready = sum(1 for e in range(E - 1) if ev(e, 'phase') == 999 and s.event_ready(e, alert)[0] != -1)
        out = [k for k in hidden if alert[k] == 0]
        came_out.update(out)
        log(len(out))
        if not (rng.randrange(10) < diff + 4 or s.b('nlog') < 6 or ready == 0):
            continue
        hid = False
        while True:
            for tries in range(999):
                p = site(rng.randrange(real))
                if alert[p] >= 0:
                    break
            else:
                tries = 999
            if tries == 999 or s.b('nlog') <= 8:
                break
            busy = any(ev(e, 'phase') == 999 and 0 <= ev(e, 'participant') < s.count('participant') and
                       site(ev(e, 'participant')) == p for e in range(E))
            if busy and ready or hid and s.get('site', p, 'known') & 0xF:
                break
            alert[p], hid = -2, True
            log(1)
        if tries == 999 and ready == 0:
            break
        if ready:
            for tries in range(20000):     # (an event that goes ahead without a double agent gets phase 0)
                e = rng.randrange(E - 1)
                pre = s.event_ready(e, alert)[0] if ev(e, 'phase') == 999 else -1
                if pre != -1:
                    break
            else:
                return happened, came_out, now - 1000            # GAME hangs here
            kind = ev(e, 'kind')
            if not kind & 0xFFF:
                s.set('event', e, 'phase', now)
            elif kind & 0x1000 and alert[site(ev(pre, 'participant'))] < 0:
                s.set('event', e, 'phase', 0)
            elif ev(pre, 'phase') != 999:
                s.set('event', e, 'phase', ev(pre, 'phase'))
            else:
                s.set('event', e, 'phase', now)
                s.set('event', pre, 'phase', now)
                for i in range(E):
                    if ev(i, 'step') == ev(e, 'step') and i not in (e, pre):
                        s.set('event', i, 'phase', -1)
                if site(ev(pre, 'participant')) == site(ev(e, 'participant')):
                    s.set('event', e, 'phase', -1)
                    s.set('event', pre, 'phase', -1)
        done = {i for i in range(E) if ev(i, 'phase') == now}
        happened |= {i for i in range(E) if 0 <= ev(i, 'phase') != 999} - before_events
        log(len(done))
    return happened, came_out, None


SCENARIOS = [(), (('site[17].alert', -1),), (('site[12].alert', -2), ('block.nlog', 12)),
             (('site[12].alert', -2), ('event[10].kind', 0x1803)), (('site[17].alert', -3),),
             (('site[52].alert', -3), ('event[4].weight', 2)), (('site[30].alert', -1), ('site[35].alert', -2)),
             (('site[0].alert', -2), ('site[17].alert', -2), ('block.nlog', 9))]


@test
def plan_guide_simulated():
    """Random runs of GAME's half-day never do what the plan view calls impossible, and do everything else;
    nobody it calls hidden for good comes out."""
    rng = random.Random(7)
    for ops in SCENARIOS:
        s0 = cv.Save(DATA)
        for path, v in ops:
            s0.set_path(path, v)
        dead = set(s0.blocked_events(s0.alerts()))
        pending = {e for e in range(s0.count('event') - 1) if s0.get('event', e, 'phase') == 999}
        rows = s0.plan_rows()
        lost = {s0.get('participant', int(r[1].split()[0]), 'site') for r in rows
                if r[0] == 'participant' and r[5].startswith('hidden for good')}
        seen = set()
        for run in range(40):
            happened, out, hung = simulate(cv.Save(s0.to_bytes()), rng)
            assert not happened & dead and hung is None, (ops, sorted(happened & dead), hung)
            assert not out & lost, (ops, out & lost)
            seen |= happened
        assert pending - dead <= seen, (ops, sorted(pending - dead - seen))


SITES_IN_USE = [0, 9, 12, 17, 21, 24, 30, 35, 46, 50, 52]


def crime_save(game, n):
    """The test save with CRIMEn.DTA's participants, events and items in place of its own (difficulty 0: no
    red herrings; the participants live at the save's sites in use), as FINAL would start the case."""
    name = next(f for f in os.listdir(game) if f.upper() == 'CRIME%d.DTA' % n)
    d = open(os.path.join(game, name), 'rb').read()
    np_, ne = struct.unpack_from('<hh', d, 0)
    s = cv.Save(DATA)
    for name in ('difficulty', 'game_difficulty', 'nlog'):
        s.set_path('block.' + name, 0)
    s.set_path('block.crime', n)
    s.set_path('career.crime', n)
    while s.count('participant') > np_:
        del s.recs['participant'][-1], s.recs['intel'][-1]
    while s.count('participant') < np_:
        s.add_participant()
    cv.BLOCK.by_name['nparticipants'].write(s.recs['block'][0], np_)
    for P in range(np_):
        s.recs['participant'][P][:] = d[4 + P * 0x30: 4 + (P + 1) * 0x30]
        s.set('participant', P, 'site', SITES_IN_USE[P])
    base = 4 + np_ * 0x30
    s.recs['event'] = [bytearray(d[base + e * 0x2C: base + (e + 1) * 0x2C]) for e in range(ne)]
    cv.BLOCK.by_name['nevents'].write(s.recs['block'][0], ne)
    for e in range(ne - 1):
        s.set('event', e, 'phase', 999)
    for k in range(4):
        s.recs['item'][k][:] = d[base + ne * 0x2C + k * 0x12: base + ne * 0x2C + (k + 1) * 0x12]
        s.set('item', k, 'holder', -1)
    for k in SITES_IN_USE:
        s.set('site', k, 'alert', 0)
    return cv.Save(s.to_bytes())


@test
def plan_guide_crimes():
    """The same for the 13 crimes of the game (with GAMEDIR): from the start, and from states a few random
    half-days on with random arrests, people in hiding and double agents."""
    if not GAME:
        print('skip  plan_guide_crimes: no GAMEDIR')
        return
    rng = random.Random(5)
    for n in range(13):
        start = crime_save(GAME, n)
        assert not [p for p in start.check() if p.level == 'error'], n
        for case in range(6):
            s0 = cv.Save(start.to_bytes())
            if case:
                simulate(s0, rng, ticks=rng.randrange(1, 25))
                for P in range(s0.count('participant')):
                    if rng.random() < 0.25:
                        s0.set('site', s0.get('participant', P, 'site'), 'alert', rng.choice([-1, -2, -3, 0]))
                s0.set_path('block.nlog', rng.choice([3, 7, 9, 20, s0.b('nlog')]))
            dead = set(s0.blocked_events(s0.alerts()))
            pending = {e for e in range(s0.count('event') - 1) if s0.get('event', e, 'phase') == 999}
            rows = s0.plan_rows()
            lost = {s0.get('participant', int(r[1].split()[0]), 'site') for r in rows
                    if r[0] == 'participant' and r[5].startswith('hidden for good')}
            resolved, hangs = set(), 0
            for run in range(5):
                sim = cv.Save(s0.to_bytes())
                happened, out, hung = simulate(sim, rng)
                assert not happened & dead, ('crime %d' % n, case, sorted(happened & dead))
                assert not out & lost, ('crime %d' % n, case, out & lost)
                assert hung != 0 or rows[0][5].startswith('GAME hangs'), ('crime %d' % n, case, 'hangs')
                hangs += hung is not None
                resolved |= {e for e in pending if sim.get('event', e, 'phase') != 999}
            assert hangs or pending - dead <= resolved, ('crime %d' % n, case, sorted(pending - dead - resolved))


def game_files_b64():
    """The player's FINAL.EXE, GAME.EXE, TEXT.DTA and CLUES.TXT (with GAMEDIR), base64."""
    if not GAME:
        return None
    names = {f.upper(): f for f in os.listdir(GAME)}
    return {n: base64.b64encode(open(os.path.join(GAME, names[n]), 'rb').read()).decode()
            for n in cv.GameFiles.NAMES if n in names}


def fixture(name):
    return cv.Save.load(os.path.join(ROOT, 'tests', 'frontend', 'data', name))


@test
def game_words():
    """The game's own words, from the player's files (with GAMEDIR), as the original showed them: FINAL's
    debrief chronology and GAME's clues. The saves are made from snapshots of the originals' data
    segments (tests/emu/ds_to_save.py) taken while they showed those screens (tests/frontend/
    final_after_case.cap, game_review_clues.cap); the expected lines are read off those frames."""
    files = cv.GameFiles()
    assert files.missing('FINAL.EXE', 'TEXT.DTA') == 'needs FINAL.EXE and TEXT.DTA'
    assert not files.add('FINAL.EXE', b'MZ' + bytes(0x40)) and 'FINAL.EXE' in files.problems
    assert cv.read_text('*A\nx $P y\n*B\n', '*A', [('$P', 'q')]) == 'x q y ' and cv.read_text('', '*A', []) is None
    assert cv.read_text('*A\n*a\n\n  one\n\ntwo\n*B\n', '*a', []) == 'one two '
    if not GAME:
        print('skip  game_words: no GAMEDIR')
        return
    files = cv.GameFiles.from_folder(GAME)
    assert files.missing(*cv.GameFiles.NAMES) is None, files.problems
    assert files.final['months'][0] == 'Jan' and files.game['placeholders'][0] == '$KEY'
    lines = [r[2] for r in fixture('final_after_case.sve').timeline(files)]
    said = [x for x in lines if not x.startswith('"')]
    assert said[:12] == [
        'Selim Hosayn (Organizer) Rev. Guards/Washington', 'sent message to',
        'Suleiman Agha (Researcher) Muslim Jihad/Amman',
        'Selim Hosayn (Organizer) Rev. Guards/Washington', 'sent message to',
        'Hasana Hansen (Inside Contact) Mossad/Athens',
        'Hasana Hansen (Inside Contact) Mossad/Athens', 'sent message to',
        'Alice Kerensky (Alarm Specialist) Marxists/Rome',
        'Alice Kerensky (Alarm Specialist) Marxists/Rome', 'Bought parts',
        'Alice Kerensky (Alarm Specialist) now has the Alarm Bypass'], said[:12]
    assert said[-14:] == [
        'Hasana Hansen went into hiding.', 'Mission completed.', 'Alice Kerensky went into hiding.', 'Mission completed.',
        'Agent A (Mastermind) ', 'Met with', 'Haround Murad (Courier) PFO/Baghdad',
        'Agent A (Mastermind) now has the Stolen Goods',
        'Haround Murad went into hiding.', 'Mission completed.',
        'Selim Hosayn went into hiding.', 'Mission completed.',
        'Agent A went into hiding.', 'Mission completed.'], said[-14:]
    quoted = [x for x in lines if x.startswith('"')]
    assert len(quoted) == 7 and quoted[1].startswith('"It is vital that you provide us details of the security ') \
        and quoted[-1].startswith('"Dear Mastermind.') and all(x.endswith('"') for x in quoted)
    assert [r[1] for r in fixture('final_after_case.sve').timeline(files) if r[1]][:4] == ['Jan 01', 'Jan 01',
                                                                                         'Jan 02', 'Jan 03']
    clues = [(r[3], r[4], r[5]) for r in fixture('game_review_clues.sve').clue_rows(files)]
    assert clues == [
        ('CIA/Amman', 'We have located North Ave. 54 in the city of Amman.', 'File Record Search'),
        ('CIA/Amman', 'This photograph appears on Swiss Passport #7.', 'File Record Search'),
        ('CIA/Washington', 'Swiss Passport #7 was last recorded in Washington.', 'Local Informant'),
        ('CIA/Rome', 'We have located La Paz Blvd. 47 in the city of Rome.', 'File Record Search'),
        ('CIA/Rome', 'Telegram W.Union #3 has been traced building security specialist.', 'INTERPOL Data Base'),
        ('CIA/London', 'This person was identified by tenants at North Ave. 54.', 'Covert Surveillance')], clues
    # a changed file shows: the words come from it, not from the editor
    final = bytearray(cv.exe_image(open(os.path.join(GAME, next(f for f in os.listdir(GAME)
                                                                   if f.upper() == 'FINAL.EXE')), 'rb').read()))
    at = cv.EXES['FINAL.EXE'][1] + cv.FINAL_TEXTS['hid']
    final[at:at + 18] = b' hid.'.ljust(18, b'\0')
    mz = bytearray(0x20)
    mz[0:2] = b'MZ'
    total = len(final) + 0x20
    mz[2:10] = struct.pack('<4H', total % 512, (total + 511) // 512, 0, 2)    # (header: 2 paragraphs)
    assert files.add('FINAL.EXE', bytes(mz) + bytes(final)), files.problems     # (an unpacked one: catool unexe)
    assert 'Alice Kerensky hid.' in [r[2] for r in fixture('final_after_case.sve').timeline(files)]
    # CRIME12 as shipped: no event can count as the crime (a fixed CRIME12.DTA gives one a weight of 5 or more)
    c = crime_save(GAME, 12)
    shipped = all(c.get('event', e, 'weight') < 5 for e in range(c.count('event')))
    warned = [p.path for p in c.check() if p.text.startswith('no event has a weight of 5')]
    assert warned == (['event[18].weight'] if shipped else []), warned
    row = [r for r in c.plan_rows() if r[0] == 'crime'][0]
    assert not shipped or row[2] == 'no event: none has weight 5 or more' and \
        row[5].startswith('FINAL counts it as prevented')
    assert not any(p.text.startswith('no event has a weight of 5') for p in cv.Save(DATA).check())


@test
def numbers_as_typed():
    s = cv.Save(DATA)
    alert = s.parse_path('site[9].alert')[2]
    assert cv.parse_number('0x10') == 16 and cv.parse_number(' -3 ') == -3 and cv.parse_number('-1  arrested') == -1
    assert cv.parse_number('hiding', alert) == -2 and refused(cv.parse_number, 'nosuch', alert)
    assert cv.clock_text(1560) == 'day 2, 02:00' and cv.clock_text(-1) == 'before the start'


def python_side(plan):
    """What tests/web/model_check.js prints, from tools/cvsave.py."""
    s = cv.Save(base64.b64decode(plan['save']))
    errors = []
    for op, *args in plan['ops']:
        try:
            if op == 'set_path':
                s.set_path(args[0], args[1])
            elif op == 'add_participant':
                s.add_participant()
            elif op == 'remove_participant':
                s.remove_participant()
            elif op == 'add_event':
                s.add_event()
            elif op == 'remove_event':
                s.remove_event()
            elif op == 'apply_json':
                s.apply_json(args[0])
            elif op == 'set_cases':
                s.set('career', 0, 'record', [cv.CareerCase(*c) for c in args[0]])
            elif op == 'set_raw':
                s.set(args[0], args[1], args[2], bytes.fromhex(args[3]))
            elif op == 'poke':
                data = bytes.fromhex(args[3])
                s.recs[args[0]][args[1]][args[2]:args[2] + len(data)] = data
            errors.append(None)
        except (ValueError, cv.FormatError) as e:
            errors.append(str(e))
    out = {'bytes': base64.b64encode(s.to_bytes()).decode(), 'errors': errors, 'json': s.to_json(),
           'check': [[p.level, p.path, p.text] for p in s.check()], 'rows': [], 'labels': {}, 'parts': [], 'refs': []}
    for sec in cv.SECTIONS:
        out['labels'][sec.key] = []
        for i in range(s.count(sec.key)):
            out['labels'][sec.key].append(s.label(sec.key, i))
            for f in sec.rec.fields:
                v = f.read(s.recs[sec.key][i])
                out['rows'].append([s.path(sec.key, i, f.name), s.show(f, v), s.meaning(f, v, sec.key, i)])
                if f.kind == 'int' and f.flaglike and i < 4:
                    out['parts'].append([s.path(sec.key, i, f.name), [[p.name, p.get(v)] for p in s.parts(f)]])
    for key in ('participant', 'site', 'org', 'city', 'event'):
        for i in range(min(s.count(key), 24)):
            out['refs'].append([key, i, s.references(key, i)])
    out['plan'] = [list(r) for r in s.plan_rows()]
    out['places'] = [list(r) for r in s.place_rows()] + [[list(e) for e in s.city_menu(c)] for c in range(s.count('city'))]
    out['places'] += [[c, o, s.presence(c, o)] for o in (1, 4, 12) for c in range(16)]
    out['places'] += [[list(r) for r in s.place_rows(o)] for o in (1, 6, 12)]
    if plan.get('other'):
        out['diff'] = s.diff(cv.Save(base64.b64decode(plan['other'])))
    if plan.get('game'):
        files = cv.GameFiles()
        for name, data in sorted(plan['game'].items()):
            files.add(name, base64.b64decode(data))
        out['files'] = {'final': files.final, 'game': files.game, 'problems': files.problems}
        out['timeline'] = [list(r) for r in s.timeline(files)]
        out['clues'] = [list(r) for r in s.clue_rows(files)]
    return json.loads(json.dumps(out))


PLANS = {
    'unchanged': [],
    'edits': [
        ['set_path', 'career.code_name', 'Natasha'], ['set_path', 'career.code_name', 'x' * 16],
        ['set_path', 'career.code_name', 'Nata\u0161a'], ['set_path', 'career.plot_item', 'A \\x8e and \\n'],
        ['set_path', 'site[0].identity.first name', 8], ['set_path', 'site[0].identity.surname', 3],
        ['set_path', 'site[0].identity.man', True], ['set_path', 'site[9].identity.colouring', 3],
        ['set_path', 'site[9].alert', -2], ['set_path', 'block.skills.cryptography', 3],
        ['set_path', 'block.skills.combat', 4], ['set_path', 'career.mm_caught.2 Ian Hansen (Jamaican Gang)', 1],
        ['set_path', 'career.mm_caught', 0xFFFFFFFF], ['set_path', 'career.mm_caught.31', 0],
        ['set_path', 'career.mm_caught.bit 31', 0], ['set_path', 'block.jailbreak', 5],
        ['set_path', 'block.gfx_word', 0x4D], ['set_path', 'org[4].nationality', 30],
        ['set_path', 'event[3].kind.other participant', 7], ['set_path', 'event[4].kind.meeting', 0],
        ['set_path', 'log[0].seen.name', True], ['set_path', 'activity.city[1]', 7], ['set_path', 'item[0].holder', 21],
        ['set_path', 'building[0].rooms_known', 0xFFFFFFFF], ['set_path', 'building[1].rooms_known.room 31', 1],
        ['set_path', 'clue[0].subject.what', 4], ['set_path', 'block.nparticipants', 12],
        ['set_cases', [[11, 1, 0x83, 420, 5], [3, 2, 0x41, -10, 0], [4, 7, 0x80, 5, 30]]],
        ['add_participant'], ['set_path', 'participant[11].role', 'Spare'], ['add_event'],
        ['set_path', 'event[17].text', 'Met with'], ['set_path', 'event[17].participant', 11], ['remove_event'],
        ['remove_participant'], ['apply_json', {'career': {'rank': 7, 'points': 1234}}],
        ['apply_json', {'career': {'rank': 'x'}}], ['apply_json', {'nosuch': {}}], ['set_path', 'career.rank', 99999],
        ['set_path', 'career.rank', '7'], ['set_raw', 'block', 0, 'unused_10', '00112233445566778899aabbccddeeff'],
        ['set_path', 'block.unused_10', 'zz'], ['set_path', 'participant[1].flags.a woman', 1],
        ['set_path', 'block.options', 0x0040], ['set_path', 'block.difficulty', 3],
        ['set_path', 'building[16].flags', 8], ['set_path', 'building[17].flags', 0],
        ['set_path', 'clue[1].activity', 0x0257], ['set_path', 'clue[1].subject', 0x0803],
        ['set_path', 'clue[2].activity', 0x0957], ['set_path', 'org[5].presence_div', 0]],
    'broken': [
        ['set_path', 'event[17].participant', 0], ['set_path', 'event[2].participant', -1],
        ['set_path', 'participant[0].site', 64], ['set_path', 'participant[1].site', 1], ['set_path', 'block.nlog', 200],
        ['set_path', 'block.difficulty', 4], ['set_path', 'career.mission_set', 0], ['set_path', 'org[2].nationality', -1],
        ['poke', 'career', 0, 0x7A, '78' * 16], ['poke', 'career', 0, 0x8A, '11000000' * 128],
        ['set_path', 'event[0].kind', 0x200 | 20], ['set_path', 'clue[0].participant', 40]],
    'plan': [
        ['set_path', 'site[17].alert', -1], ['set_path', 'site[35].alert', -2], ['set_path', 'site[30].alert', -3],
        ['set_path', 'site[12].alert', -2], ['set_path', 'event[14].kind', 0x1904], ['set_path', 'block.nlog', 9],
        ['set_path', 'event[3].phase', 5], ['set_path', 'event[8].phase', -1], ['set_path', 'item[0].holder', 12]],
    'plan_hidden': [
        ['set_path', 'site[12].alert', -2], ['set_path', 'site[52].alert', -3], ['set_path', 'event[4].weight', 2],
        ['set_path', 'site[35].alert', -2], ['set_path', 'event[11].kind', 0x1801], ['set_path', 'block.nlog', 12]],
    'plan_rescue': [
        ['set_path', 'site[12].alert', -2], ['set_path', 'event[10].kind', 0x1803], ['set_path', 'block.nlog', 12]],
    'plan_quirks': [['set_path', 'event[15].kind', 0x0905], ['set_path', 'event[16].kind', 0x0804],
                    ['set_path', 'event[9].step', 2], ['set_path', 'site[52].alert', -1], ['set_path', 'block.nlog', 9]],
    'plan_hang': [['set_path', 'site[12].alert', -2], ['set_path', 'event[10].kind', 0x1803], ['set_path', 'block.nlog', 5]],
    'plan_later': [['set_path', 'site[0].alert', -2], ['set_path', 'site[17].alert', -2], ['set_path', 'block.nlog', 9]],
    'plan_hard': [
        ['set_path', 'block.game_difficulty', 2], ['set_path', 'site[21].alert', -1], ['set_path', 'block.nlog', 3]],
    'resized': [
        ['add_participant'], ['add_participant'], ['add_event'], ['add_event'],
        ['apply_json', {'event': [{}] * 19}], ['set_path', 'event[18].participant', -1]],
}


def run_web_model(plan):
    node = shutil.which('node')
    if not node:
        return None
    with tempfile.NamedTemporaryFile('w', suffix='.json', delete=False) as fh:
        json.dump(plan, fh)
    try:
        r = subprocess.run([node, os.path.join(ROOT, 'tests', 'web', 'model_check.js'), fh.name], capture_output=True,
                           text=True)
    finally:
        os.unlink(fh.name)
    assert r.returncode == 0, r.stderr
    return json.loads(r.stdout)


def first_difference(a, b, where=''):
    if type(a) is not type(b):
        return '%s: %r | %r' % (where, a, b)
    if isinstance(a, dict):
        for k in list(a) + [k for k in b if k not in a]:
            if k not in a or k not in b:
                return '%s.%s: only in %s' % (where, k, 'python' if k in a else 'web')
            d = first_difference(a[k], b[k], '%s.%s' % (where, k))
            if d:
                return d
    elif isinstance(a, list):
        for k, (x, y) in enumerate(zip(a, b)):
            d = first_difference(x, y, '%s[%d]' % (where, k))
            if d:
                return d
        if len(a) != len(b):
            return '%s: %d | %d items' % (where, len(a), len(b))
    elif a != b:
        return '%s: %r | %r' % (where, a, b)
    return None


@test
def web_model_agrees():
    if not shutil.which('node'):
        print('      (node not found: the web model is not compared)')
        return
    game = game_files_b64()
    for name, ops in PLANS.items():
        plan = {'save': base64.b64encode(DATA).decode(), 'other': base64.b64encode(DATA).decode(), 'ops': ops}
        if game and name in ('unchanged', 'plan', 'edits'):
            plan['game'] = game
        py, web = python_side(plan), run_web_model(plan)
        d = first_difference(py, web)
        assert d is None, '%s: python | web differ at %s' % (name, d)
    for fixture in ('final_after_case.sve', 'game_review_clues.sve') if game else ():
        data = open(os.path.join(ROOT, 'tests', 'frontend', 'data', fixture), 'rb').read()
        plan = {'save': base64.b64encode(data).decode(), 'ops': [], 'game': game}
        py, web = python_side(plan), run_web_model(plan)
        d = first_difference(py, web)
        assert d is None, '%s: python | web differ at %s' % (fixture, d)
    for name, ops in PLANS.items():
        plan = {'save': base64.b64encode(DATA).decode(), 'other': base64.b64encode(DATA).decode(), 'ops': ops}
        py, web = python_side(plan), run_web_model(plan)
        d = first_difference(py, web)
        assert d is None, '%s: python | web differ at %s' % (name, d)
        if name == 'edits':
            assert None in py['errors'] and len([e for e in py['errors'] if e]) >= 10, py['errors']
        if name == 'broken':
            assert len(py['check']) >= 10, py['check']


GAME = None


def main():
    global GAME
    GAME = sys.argv[1] if len(sys.argv) > 1 else None
    bad = 0
    for t in tests:
        try:
            t()
            print('ok    %s' % t.__name__)
        except AssertionError as e:
            bad += 1
            print('FAIL  %s: %s' % (t.__name__, e))
    print('cvsave: %d of %d passed' % (len(tests) - bad, len(tests)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
