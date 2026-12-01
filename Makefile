# nanohardcore - host builds, tests and the RV32 (NanoCore ISA) build + emulation
CC      ?= gcc
CFLAGS  ?= -O2 -std=gnu99 -Wall -Wextra
DSP      = dsp/bd909.c dsp/sd909.c dsp/metal909.c dsp/hh909.c dsp/cym909.c dsp/cb909.c dsp/tom909.c dsp/clap909.c dsp/rs909.c dsp/sherman.c dsp/mackie.c dsp/mkcirc.c dsp/seq.c dsp/chain.c
RVFLAGS  = --target=riscv32-unknown-elf -march=rv32imafdc -mabi=ilp32d -O2 -ffreestanding \
           -fno-builtin -nostdlib -msmall-data-limit=0 -fno-pic

.PHONY: all render test rv ui clean

all: render

build:
	mkdir -p build out

# offline renders of all demo scenarios -> out/*.wav
render: build
	$(CC) $(CFLAGS) -o build/render host/render.c $(DSP) -lm
	./build/render out

# vector UI frames (boot screen) -> out/vec/*.ppm, every 40 ms
ui: build
	$(CC) $(CFLAGS) -o build/vecshot host/vecshot.c ui/vec.c
	mkdir -p out/vec && ./build/vecshot out/vec $$(seq 0 40 3600)
	$(CC) $(CFLAGS) -o build/uishot host/uishot.c ui/hcui.c ui/vec.c $(DSP) -lm
	./build/uishot out/vec

# regression gate: builds the measurement programs and fails when a documented
# property (909 pitch track, Mackie EQ, Sherman resonance/aliasing, MIDI map) drifts
test:
	python3 test/check.py

# cross-compile for the NanoCore ISA and count instructions in Unicorn
# (needs clang + ld.lld, pip install unicorn pyelftools)
rv: build
	for f in $(DSP) rv/harness.c; do clang $(RVFLAGS) -c $$f -o build/$$(basename $$f .c).rv.o || exit 1; done
	ld.lld -Ttext=0x10000 -e _start build/harness.rv.o build/chain.rv.o build/bd909.rv.o \
	  build/sherman.rv.o build/mackie.rv.o build/mkcirc.rv.o build/seq.rv.o \
	  build/sd909.rv.o build/metal909.rv.o build/hh909.rv.o build/cym909.rv.o build/cb909.rv.o \
	  build/tom909.rv.o build/clap909.rv.o build/rs909.rv.o -o rv/test.elf
	llvm-size rv/test.elf
	python3 rv/emu.py

clean:
	rm -rf build rv/test.elf
