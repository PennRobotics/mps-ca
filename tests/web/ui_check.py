#!/usr/bin/env python3
"""Clicks through the web save editor (web/) in headless Chrome and checks what it does: opening, the faces,
editing a face's name in its dialog, the case (what happened, the plan) and the clues in the game's words, an organisation's
cities, a career case, a refused value, adding and removing a participant, Save (the downloaded file
must be what tools/cvsave.py makes of the same edits) and Compare. Not part of make check: it needs Python
Playwright and Chrome or Chromium (pip install playwright; python3 -m playwright install chromium, or
CHROME=/usr/bin/google-chrome).

usage: ui_check.py [GAMEDIR] [--shots DIR]     (GAMEDIR: for FACES.PIC and FACESF.PIC)"""
import functools
import http.server
import os
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import cvsave as cv  # noqa: E402

SAVE = os.path.join(ROOT, 'tests', 'frontend', 'data', 'dosbox_cv0.sve')


def main():
    from playwright.sync_api import sync_playwright
    args = sys.argv[1:]
    shots = None
    if '--shots' in args:
        k = args.index('--shots')
        shots = args[k + 1]
        del args[k:k + 2]
        os.makedirs(shots, exist_ok=True)
    game = args[0] if args else None
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *a):
            pass
    handler = functools.partial(Quiet, directory=os.path.join(ROOT, 'web'))
    httpd = http.server.ThreadingHTTPServer(('127.0.0.1', 0), handler)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    problems, fails = [], []

    def expect(ok, what):
        print('ok    ' if ok else 'FAIL  ', what)
        if not ok:
            fails.append(what)

    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, headless=True)
        page = browser.new_page(viewport={'width': 1280, 'height': 860}, accept_downloads=True)
        page.on('console', lambda m: problems.append(m.text) if m.type == 'error' else None)
        page.on('pageerror', lambda e: problems.append(str(e)))
        page.on('dialog', lambda d: (problems.append('alert: ' + d.message), d.accept()))
        page.goto('http://127.0.0.1:%d/index.html' % httpd.server_address[1])

        def shot(name):
            if shots:
                page.screenshot(path=os.path.join(shots, name + '.png'))
        shot('welcome')
        if game:
            names = {f.upper(): f for f in os.listdir(game)}
            page.set_input_files('#f-faces', [os.path.join(game, names[n]) for n in (
                'FACES.PIC', 'FACESF.PIC', 'FINAL.EXE', 'GAME.EXE', 'TEXT.DTA', 'CLUES.TXT')])
        page.set_input_files('#f-open', SAVE)
        page.wait_for_selector('#main:not([hidden])')
        expect('11 participants, 18 events' in page.inner_text('#status'), 'opens the save')
        shot('overview')
        problems_ui = page.locator('tr.problem').count()
        expect(problems_ui == page.evaluate('window.cvsaveEditor.state.save.check().length'),
               'the Overview lists what Check finds (%d)' % problems_ui)
        page.click('#tree [data-node="sec:site"]')
        cards = page.locator('.card').count()
        expect(cards == 11, 'Sites shows the 11 sites in use (%d)' % cards)
        if game:
            expect(page.locator('.card canvas.face').count() == 11, 'Sites draws 11 faces')
            page.check('input[name=view][value=watch]')
            shot('people_watch')
            expect(page.locator('.card canvas.face').first.get_attribute('width') == '112', 'the watch view')
            page.check('input[name=view][value=photo]')
            page.click('#tree [data-node=masterminds]')
            expect(page.locator('.card canvas.face').count() == 26, 'the 26 MasterMind portraits')
            shot('masterminds')
            page.click('#tree [data-node="sec:site"]')
        page.click('#tree [data-node=places]')
        table = page.inner_text('#table')
        expect('ObensGrabbe 19' in table and 'Holmley Park 16' in table and 'Mossad active cel' in table,
               'City menus: buildings and the addresses clues gave')
        shot('places')
        page.dblclick('tr.row.partial >> nth=0')
        expect(page.inner_text('#toolbar .title').startswith('clue 0'), 'an address opens its clue')
        page.click('#tree [data-node=case]')
        table = page.inner_text('#table')
        if game:
            expect('Deirdre Olsen (Organizer) Red Battalion/Rome' in table and 'sent message to' in table and
                   table.count('"') >= 2, 'The case: what has happened, in FINAL\'s words')
            shot('case')
            page.click('#tree [data-node="sec:clue"]')
            table = page.inner_text('#table')
            expect('We have located ObensGrabbe 19 in the city of Athens.' in table and 'File Record Search' in table,
                   'Clues: in GAME\'s words')
            shot('clues')
            page.dblclick('tr.row >> nth=2')
            expect(page.inner_text('#toolbar .title').startswith('clue 2'), 'a clue row opens its clue')
            page.reload()
            page.set_input_files('#f-open', SAVE)
            page.wait_for_selector('#main:not([hidden])')
            page.click('#tree [data-node="sec:clue"]')
            expect('Swiss Passport #14 was last recorded in Rome.' in page.inner_text('#table'),
                   'the browser keeps the game files')
        else:
            expect('needs FINAL.EXE and TEXT.DTA' in table, 'the case asks for the game files')
        page.click('#tree [data-node=case]')
        table = page.inner_text('#table')
        expect('ready: #3, #8' in table and 'If arrested now' in table and 'Stolen Goods' in table, 'The case: the plan')
        shot('plan')
        page.dblclick('tr.row:has-text("#12 Theft") >> nth=0')
        expect(page.inner_text('#toolbar .title').startswith('event 12'), 'a plan row opens its event')
        page.click('#tree [data-node="sec:org"]')
        page.click('tr.row[data-id="rec:org:12"]')
        page.click('#toolbar button:has-text("Cities where it is known")')
        expect(page.inner_text('#toolbar .title') == 'City menus: where Max knows of Red Battalion' and
               page.locator('tr.row').count() == 2 and 'Red Battalion hideout' in page.inner_text('#table'),
               'an organisation\'s cities: the City menus, filtered')
        shot('org_cities')
        page.dblclick('tr.row:has-text("Beirut")')
        expect(page.inner_text('#toolbar .title').startswith('building 74'), 'a city of the organisation opens its building')
        if game:
            page.click('#tree [data-node="sec:site"]')
            page.click('.card[data-node="rec:site:21"]')
            expect(page.locator('#facebox canvas.face').get_attribute('width') == '216', 'the facebox: a larger photo')
            page.check('input[name=view][value=watch]')
            expect(page.locator('#facebox canvas.face').get_attribute('width') == '224', 'the facebox: the person when watching')
            shot('facebox_watch')
            page.check('input[name=view][value=photo]')
        page.click('#tree [data-node="sec:site"]')
        page.click('.card[data-node="rec:site:0"]')
        page.dblclick('tr.row[data-id="site[0].identity"]')
        page.wait_for_selector('#dlg[open]')
        page.locator('#dlg-body select').first.select_option('8')           # first name 8: Deirdre
        shot('identity')
        page.click('#dlg-buttons button.primary')
        expect('Deirdre Merrick' in page.inner_text('tr.row[data-id="site[0].identity"]'), 'a new first name')
        page.click('#tree [data-node="career_record"]')
        page.click('#toolbar button:has-text("Add case")')
        page.wait_for_selector('#dlg[open]')
        page.check('#dlg-body input[type=checkbox] >> nth=1')
        page.select_option('#dlg-body select', '20')
        page.click('#dlg-buttons button.primary')
        expect(page.locator('tr.row').count() == 1, 'a career case')
        page.click('#tree [data-node="rec:career:0"]')
        page.dblclick('tr.row[data-id="career.rank"]')
        page.fill('#dlg-body input', '99999')
        page.click('#dlg-buttons button.primary')
        expect(page.inner_text('#dlg-error') == 'rank takes -32768 to 32767', 'a refused value')
        page.fill('#dlg-body input', '7')
        page.click('#dlg-buttons button.primary')
        page.click('#tree [data-node="sec:participant"]')
        page.click('#toolbar button:has-text("Add participant")')
        expect('12 participants' in page.inner_text('#status'), 'Add participant')
        page.click('#toolbar button:has-text("Remove the last participant")')
        expect('11 participants' in page.inner_text('#status'), 'Remove the last participant')
        expect(all(page.locator(b).count() == 0 for b in ('#b-undo', '#b-redo', '#b-check', '#b-export', '#b-import')),
               'no Undo, Redo, Check or JSON buttons')
        with page.expect_download() as dl:
            page.click('#b-save')
        got = open(dl.value.path(), 'rb').read()
        want = cv.Save.load(SAVE)
        want.set_path('site[0].identity.first name', 8)
        want.set('career', 0, 'record', [cv.CareerCase(0, 0, 0x80, 0, 20)])
        want.set_path('career.rank', 7)
        expect(dl.value.suggested_filename == 'dosbox_cv0.sve' and got == want.to_bytes(),
               'Save downloads what tools/cvsave.py makes of the same edits')
        page.set_input_files('#f-compare', SAVE)
        page.wait_for_selector('#dlg[open]')
        expect(page.inner_text('#dlg-title') == 'Compared with dosbox_cv0.sve: 3 differences', 'Compare')
        shot('compare')
        browser.close()
    httpd.shutdown()
    expect(not problems, 'no errors in the page%s' % (': %s' % problems if problems else ''))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
