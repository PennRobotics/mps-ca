# Covert Action engine reimplementation - C11 + SDL2
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wno-unused-parameter -MMD -MP
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null)

CORE_SRC := src/core/fileio.c src/core/png.c src/core/video.c src/core/crc32.c src/core/version.c \
            src/formats/lzw.c src/formats/pic.c src/formats/driver.c \
            src/formats/cat.c src/formats/font.c src/formats/pan.c src/formats/strtab.c src/formats/exepack.c
CORE_OBJ := $(CORE_SRC:%.c=build/%.o)

PLAT_SRC := src/platform/platform_sdl.c
PLAT_OBJ := $(PLAT_SRC:%.c=build/%.o)

# ported game code (driver, machine model, FINAL.EXE front end)
GFX_SRC  := src/gfx/mgraphic.c src/core/dosmem.c
SND_SRC  := src/snd/asound.c src/core/crc32.c
AUDIO_SRC := src/snd/asound.c src/snd/rsound.c src/snd/isound.c src/snd/tsound.c src/snd/pcspeaker.c \
             src/snd/sn76496.c src/snd/mt32.c src/snd/sound.c third_party/nuked-opl3/opl3.c

# Munt (libmt32emu, C++) emulates the Roland MT-32: make MT32=0 builds without
# it (no C++ compiler needed; --sound R then runs silently)
MT32 ?= 1
CXXFLAGS ?= -O2 -g
MUNT_SRC := $(addprefix third_party/munt/src/, Analog.cpp BReverbModel.cpp Display.cpp File.cpp \
            FileStream.cpp LA32FloatWaveGenerator.cpp LA32Ramp.cpp LA32WaveGenerator.cpp \
            MidiStreamParser.cpp Part.cpp Partial.cpp PartialManager.cpp Poly.cpp ROMInfo.cpp Synth.cpp \
            Tables.cpp TVA.cpp TVF.cpp TVP.cpp sha1/sha1.cpp SampleRateConverter.cpp \
            c_interface/c_interface.cpp srchelper/InternalResampler.cpp \
            srchelper/srctools/src/FIRResampler.cpp srchelper/srctools/src/SincResampler.cpp \
            srchelper/srctools/src/IIR2xResampler.cpp srchelper/srctools/src/LinearResampler.cpp \
            srchelper/srctools/src/ResamplerModel.cpp)
ifeq ($(MT32),0)
MUNT_OBJ :=
LINK := $(CC)
build/src/snd/mt32.o: CFLAGS += -DCA_NO_MT32
else
MUNT_OBJ := $(MUNT_SRC:%.cpp=build/%.o)
LINK := $(CXX)
endif
GFX_OBJ  := $(GFX_SRC:%.c=build/%.o)
GAME_SRC := src/game/machine.c src/game/prog.c src/game/final/final.c src/game/final/create.c src/game/final/case.c src/game/final/crt.c src/game/final/fame.c src/game/final/load.c src/game/final/debrief.c src/game/final/dossier.c \
            src/game/game/game.c src/game/game/time.c src/game/game/plan.c src/game/game/world.c src/game/game/clue.c src/game/game/report.c src/game/game/city.c src/game/game/cia.c src/game/game/review.c src/game/game/travel.c src/game/game/summary.c src/game/game/field.c src/game/game/crypto.c src/game/game/stubs.c src/game/game/dsmap.c \
            src/game/code/code.c src/game/code/dsmap.c \
            src/game/bug/bug.c src/game/bug/dsmap.c src/game/bug/gmap.c \
            src/game/chase/chase.c src/game/chase/dsmap.c \
            src/game/tac/tac.c src/game/tac/map.c src/game/tac/play.c src/game/tac/guards.c src/game/tac/view.c src/game/tac/actions.c src/game/tac/dsmap.c src/game/tac/gmap.c
GAME_OBJ := $(GAME_SRC:%.c=build/%.o)
AUDIO_OBJ := $(AUDIO_SRC:%.c=build/%.o)

all: build/catool build/caview build/covert

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/catool: $(CORE_OBJ) build/tools/catool.o
	$(CC) $(CFLAGS) -o $@ $^

build/src/platform/%.o: src/platform/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c $< -o $@

build/tools/caview.o: tools/caview.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c $< -o $@

build/caview: $(CORE_OBJ) $(PLAT_OBJ) build/tools/caview.o
	$(CC) $(CFLAGS) -o $@ $^ $(SDL_LIBS) -lm

build/src/game/%.o: src/game/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c $< -o $@

build/tools/covert.o: tools/covert.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c $< -o $@

build/third_party/munt/%.o: third_party/munt/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -DMT32EMU_WITH_INTERNAL_RESAMPLER -DMT32EMU_WITH_SNPRINTF -DMT32EMU_WITH_EXP2F -c $< -o $@

build/covert: $(CORE_OBJ) $(PLAT_OBJ) $(GFX_OBJ) $(GAME_OBJ) $(AUDIO_OBJ) $(MUNT_OBJ) build/tools/covert.o
	$(LINK) $(filter-out -std=% -MMD -MP -W%,$(CFLAGS)) -o $@ $^ $(SDL_LIBS) -lm

# differential test of the driver port against the original MGRAPHIC.EXE
# (needs Python 3 with the unicorn package): make difftest GAME=...
build/libmgrshim.so: tests/diff/mgr_shim.c $(GFX_SRC) src/gfx/mgraphic.h src/core/dosmem.h
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -shared -fPIC -Wall -Wno-unused-parameter -o $@ tests/diff/mgr_shim.c $(GFX_SRC)

build/libsndshim.so: tests/diff/snd_shim.c $(SND_SRC) src/snd/asound.h
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -shared -fPIC -Wall -Wno-unused-parameter -o $@ tests/diff/snd_shim.c $(SND_SRC)

build/librsndshim.so: tests/diff/rsnd_shim.c src/snd/rsound.c src/snd/rsound.h
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -shared -fPIC -Wall -Wno-unused-parameter -o $@ tests/diff/rsnd_shim.c src/snd/rsound.c

build/libisndshim.so: tests/diff/isnd_shim.c src/snd/isound.c src/snd/isound.h
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -shared -fPIC -Wall -Wno-unused-parameter -o $@ tests/diff/isnd_shim.c src/snd/isound.c

build/libtsndshim.so: tests/diff/tsnd_shim.c src/snd/tsound.c src/snd/tsound.h
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -shared -fPIC -Wall -Wno-unused-parameter -o $@ tests/diff/tsnd_shim.c src/snd/tsound.c

difftest: build/libmgrshim.so build/libsndshim.so build/librsndshim.so build/libisndshim.so build/libtsndshim.so
	@test -n "$(GAME)" || (echo "usage: make difftest GAME=/path/to/your/covert/files [CASES=60]"; exit 2)
	python3 tests/diff/test_mgr.py "$(GAME)" $(or $(CASES),60)
	python3 tests/diff/test_snd.py "$(GAME)" $(or $(SEQUENCES),40)
	python3 tests/diff/test_rsnd.py "$(GAME)" $(or $(SEQUENCES),40)
	python3 tests/diff/test_isnd.py "$(GAME)" $(or $(SEQUENCES),40)
	python3 tests/diff/test_tsnd.py "$(GAME)" $(or $(SEQUENCES),40)

# make check GAME=/path/to/MPS/COVERT
# The front-end checks run the port headless on a virtual clock and compare
# screens with CRCs taken from the original running in DOSBox.
# The .cap files replay key sequences recorded from the original running under
# tests/emu (screen at every key, and the state handed to the next program).
FRONTEND_CHECKS := tests/frontend/intro_menu.cas tests/frontend/skip_intro.cas
RECORDED_CHECKS := $(sort $(wildcard tests/frontend/*.cap)) $(sort $(wildcard tests/port/*.cap))
build/keytest: $(CORE_OBJ) $(PLAT_OBJ) build/tests/unit/keys.o
	$(CC) $(CFLAGS) -o $@ $^ $(SDL_LIBS) -lm

build/tests/unit/%.o: tests/unit/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c $< -o $@

check: build/catool build/covert build/keytest
	@test -n "$(GAME)" || (echo "usage: make check GAME=/path/to/your/covert/files"; exit 2)
	./build/catool "$(GAME)" selftest
	python3 tests/static/mapcheck.py
	python3 tests/static/dosbox_points.py
	python3 tests/static/dos_makefile.py
	python3 tests/unit/cvsave_test.py "$(GAME)"
	python3 tests/unit/memmap_test.py "$(GAME)"
	python3 tests/unit/decomp_test.py
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/keytest
	@for t in $(FRONTEND_CHECKS); do echo "== $$t"; \
	  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/covert "$(GAME)" --virtual-clock --sound A \
	    --adlib-timing --seed 1 --script $$t || exit 1; done
	@for t in $(RECORDED_CHECKS); do tmp=$$(mktemp -d); \
	  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/covert "$(GAME)" --test $$t --save-dir $$tmp \
	    > $$tmp/log 2>&1; st=$$?; grep -v "is not ported yet" $$tmp/log; rm -rf $$tmp; [ $$st -eq 0 ] || exit 1; done

# Run the original programs under an emulator (tests/emu, needs Python 3 with
# unicorn and Pillow) and compare them with the port on new key sequences and
# seeds: make emucheck GAME=... [RUNS=10]
emucheck: build/covert build/catool
	@test -n "$(GAME)" || (echo "usage: make emucheck GAME=/path/to/your/covert/files [RUNS=10]"; exit 2)
	python3 tests/emu/fuzz.py "$(GAME)" $(or $(RUNS),10)
	python3 tests/emu/fuzz.py "$(GAME)" $(or $(RUNS),10) 0 --code
	python3 tests/emu/fuzz.py "$(GAME)" $(or $(RUNS),10) 0 --bug
	python3 tests/emu/fuzz.py "$(GAME)" $(or $(RUNS),10) 0 --chase
	python3 tests/emu/fuzz.py "$(GAME)" $(or $(RUNS),10) 0 --tac
	python3 tests/emu/savetest.py "$(GAME)"
	python3 tests/emu/cvsave_orig.py "$(GAME)"

# The DOS programs (dos/, see its README.md) built with Microsoft C 5.1 in DOSBox,
# the compiler set up once with: python3 tools/dosbuild.py install ARCHIVE (into dos/MSC51)
# make dos, or make dos MSC=DIR for a compiler elsewhere
dos:
	python3 tools/dosbuild.py make $(if $(MSC),MSC="$(MSC)")

# The decompilation (dos/DECOMP.md): build dos/$(P) (CODE so far), check it against your
# game files, write its PROGRESS.md. GAME= is remembered after the first time.
decomp:
	python3 tools/decomp/dc.py build $(or $(P),CODE) $(if $(GAME),GAME="$(GAME)") $(if $(MSC),MSC="$(MSC)")

# The memory map of the programs' data (docs/memory, see its README.md), from the
# executables and the port's sources: make memmap GAME=...
memmap:
	@test -n "$(GAME)" || (echo "usage: make memmap GAME=/path/to/your/covert/files"; exit 2)
	python3 tools/memmap.py "$(GAME)"

clean:
	rm -rf build

.PHONY: decomp all clean check difftest emucheck memmap dos

-include $(shell find build -name "*.d" 2>/dev/null)
