# The save editor in a browser

The same editor as `tools/cvsave.py`, as a web page: open a `CVn.SVE`, edit any field, download the edited
file. Nothing is uploaded anywhere; the page works on the file in the browser. It also draws the people's
faces, from the player's own `FACES.PIC` and `FACESF.PIC`, and takes the game's words (the timeline, the clues)
from their `FINAL.EXE`, `GAME.EXE`, `TEXT.DTA` and `CLUES.TXT`: nothing of the game's art or text is part of this
folder; `model.js`'s comments give the shipped text of each string it reads.

## Putting it on GitHub Pages

1. Push the repository to GitHub.
2. Settings > Pages > Build and deployment > Source: **GitHub Actions**.
3. Push a change to `web/` (or run the workflow by hand: Actions > "Save editor on GitHub Pages" > Run workflow).

`.github/workflows/pages.yml` publishes this folder; the page is at `https://<user>.github.io/<repository>/`.
Any other web server works too (copy the folder), and so does opening `index.html` from disk.

## Files

| File | What |
|---|---|
| `index.html`, `style.css` | the page |
| `app.js` | the editor: tree, tables, dialogs, Compare, faces |
| `model.js` | the saved game: the same rules as `tools/cvsave.py`'s `Save` |
| `format.js` | every field, name and help text; **generated** from `tools/cvsave.py` |
| `faces.js` | the PIC decoder and the game's ways of drawing a face |

## Changing it

`tools/cvsave.py` is the reference. After changing a field there:

```sh
python3 tools/cvsave.py --schema > web/format.js
make check      # tests/unit/cvsave_test.py: format.js up to date, both models give the same answers (needs node)
```

A change to the rules (`check`, labels, the career record, the city menus, the plan) goes into both `tools/cvsave.py` and `model.js`;
`make check` runs the same edits through both and compares everything they show. `tests/web/ui_check.py` clicks
through the page in Chrome (needs Python Playwright; see its first lines).
