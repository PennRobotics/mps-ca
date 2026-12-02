# Reference captures from the original game

`make check` already compares against values captured from the original. These
scripts let you capture new references, e.g. for screens ported in later
milestones.

Requirements: `dosbox` (0.74-3 was used), `Xvfb`, `xdotool`, `ffmpeg`, and
Python 3 with Pillow and numpy.

```sh
export DBX_GAME=/path/to/your/covert/files DBX_OUT=/tmp/cap
./dbx.sh start
./dbx.sh video          # start recording before the graphics start
./dbx.sh key 1 4 2      # VGA, AdLib, keyboard only
sleep 60; ./dbx.sh shot menu; ./dbx.sh video; ./dbx.sh stop
ffmpeg -i /tmp/cap/final_000.avi /tmp/cap/frames/f%05d.png

# still image: ours vs original (RGB and palette-index exact)
../../build/catool "$DBX_GAME" pic LABS.PIC /tmp/labs.png
./compare.py /tmp/labs.png /tmp/cap/frames/f00015.png

# animation: every distinct frame we render must occur, in order, in the capture
../../build/catool "$DBX_GAME" panframes TITLE2.PAN+CREDITS.PAN /tmp/ours 1000
./match_sequence.py /tmp/ours /tmp/cap/frames 100

# text: find a rendered string in a screenshot (ink colour 15, 8 rows)
../../build/catool "$DBX_GAME" text 0 15 "<text exactly as shown on screen>" /tmp/t.png
./find_text.py /tmp/t.png /tmp/cap/ref_menu.png 15 8
```

DOSBox names captures after the running program (`final_000.png`, ...).
Video frames are 70.086 Hz. One animation tick is about 3.45 video frames while
AdLib music plays, and 3.85 otherwise.
