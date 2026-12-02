#!/usr/bin/env bash
# mayhem/build.sh — libDaisy: host-build the fuzz harnesses (sanitized, DWARF 3) and upstream's own
# gtest unit suite (normal flags) that mayhem/test.sh runs.
#
# libDaisy is firmware for STM32H7; its top-level Makefile/CMake cross-compile with arm-none-eabi
# and are unusable on a host. Upstream's tests/ build is the host path: it compiles a handful of
# sources with -DUNIT_TEST (HAL stubs in sys/system.h, per/uart.h, per/qspi.h). Both builds below
# follow tests/CMakeLists.txt (same sources, include dirs and define) without its googletest
# submodule (libgtest-dev from apt instead). All output goes to gitignored /mayhem/build-*.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

# Run jobs in parallel (up to MAYHEM_JOBS) and fail if any of them failed.
pids=()
bg() { "$@" & pids+=($!); while [ "$(jobs -rp | wc -l)" -ge "$MAYHEM_JOBS" ]; do sleep 0.1; done; }
join() { local p rc=0; for p in "${pids[@]}"; do wait "$p" || rc=1; done; pids=(); return $rc; }

cd "$SRC"
S="$SRC/src"
FATFS="$SRC/Middlewares/Third_Party/FatFs/src"
H="$SRC/mayhem/harnesses"
INC=(-I"$S" -I"$S/sys" -I"$FATFS")
DEFS=(-DUNIT_TEST=1)

# ---------------------------------------------------------------- 1) fuzz harnesses
# Project sources the harnesses reach (the header-only parts — MidiHandler, MidiEvent, FIFO,
# WavParser, FileReader, FileTable — are compiled inside each harness TU). Two object sets:
# fuzz objects carry SanitizerCoverage (-fsanitize=fuzzer-no-link); standalone objects don't,
# so the run-once reproducers link without the libFuzzer runtime (and with no sanitizers at all
# when SANITIZER_FLAGS is empty).
OUT="$SRC/build-fuzz"
mkdir -p "$OUT/obj-fuzz" "$OUT/obj-sa"

# name|lang|source
LIBSRC=(
  "midi_parser|cxx|$S/hid/midi_parser.cpp"
  "system|cxx|$S/sys/system.cpp"
  "ff|c|$FATFS/ff.c"
  "unicode|c|$FATFS/option/unicode.c"
  "ramdisk_diskio|c|$H/ramdisk_diskio.c"
)
compile() { # <objdir> <extra flags> <lang> <src> <obj>
  local lang="$3"
  if [ "$lang" = c ]; then
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS $2 -std=gnu11 "${DEFS[@]}" "${INC[@]}" -I"$H" -c "$4" -o "$5"
  else
    $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $2 -std=gnu++17 "${DEFS[@]}" "${INC[@]}" -I"$H" -c "$4" -o "$5"
  fi
}
for e in "${LIBSRC[@]}"; do
  IFS='|' read -r n lang src <<<"$e"
  bg compile "$OUT/obj-fuzz" "-fsanitize=fuzzer-no-link" "$lang" "$src" "$OUT/obj-fuzz/$n.o"
  bg compile "$OUT/obj-sa" "" "$lang" "$src" "$OUT/obj-sa/$n.o"
done
bg $CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/lsan_off.o"
bg $CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"
join

# harness|objects it needs
HARNESSES=(
  "fuzz_midi|midi_parser system"
  "fuzz_wav_parser|"
  "fuzz_fatfs_volume|ff unicode ramdisk_diskio"
  "fuzz_file_table|ff unicode ramdisk_diskio"
  "fuzz_wav_player|ff unicode ramdisk_diskio"
)
for e in "${HARNESSES[@]}"; do
  IFS='|' read -r h objs <<<"$e"
  # WavPlayer.h includes the HAL umbrella "daisy.h"; its harness sees a host stand-in first.
  hinc=(); [ "$h" = fuzz_wav_player ] && hinc=(-I"$H/hoststub")
  fo=() so=()
  for o in $objs; do fo+=("$OUT/obj-fuzz/$o.o"); so+=("$OUT/obj-sa/$o.o"); done
  bg $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE -std=gnu++17 "${DEFS[@]}" "${hinc[@]}" "${INC[@]}" -I"$H" \
    "$H/$h.cpp" "${fo[@]}" "$OUT/lsan_off.o" -o "$OUT/$h"
  bg $CXX $SANITIZER_FLAGS $DEBUG_FLAGS -std=gnu++17 "${DEFS[@]}" "${hinc[@]}" "${INC[@]}" -I"$H" \
    "$H/$h.cpp" "${so[@]}" "$OUT/lsan_off.o" "$OUT/standalone_main.o" -o "$OUT/$h-standalone"
done
join
for e in "${HARNESSES[@]}"; do
  h="${e%%|*}"; test -x "$OUT/$h" && test -x "$OUT/$h-standalone"
done

# ---------------------------------------------------------------- 2) upstream unit suite
# Normal flags (no sanitizers, -O0 like tests/Makefile: MAX11300_gtest compares floats exactly
# and fails one case at -O1 on x86).: tests/CMakeLists.txt's `daisy` library + one binary per
# tests/*_gtest.cpp, each linked with tests/FatFsMock.cpp and gtest_main.
T="$SRC/build-tests"
mkdir -p "$T/obj"
TFLAGS=(-O0 -g $COVERAGE_FLAGS -pthread "${DEFS[@]}" "${INC[@]}" -I"$SRC/tests")
TLIB=(hid/midi_parser.cpp per/qspi.cpp sys/system.cpp ui/AbstractMenu.cpp ui/UI.cpp util/MappedValue.cpp)
tobjs=()
for f in "${TLIB[@]}"; do
  o="$T/obj/$(echo "$f" | tr / _).o"; tobjs+=("$o")
  bg $CXX -std=gnu++14 "${TFLAGS[@]}" -c "$S/$f" -o "$o"
done
bg $CC -std=gnu11 "${TFLAGS[@]}" -c "$S/util/oled_fonts.c" -o "$T/obj/oled_fonts.o"
bg $CXX -std=gnu++14 "${TFLAGS[@]}" -c "$SRC/tests/FatFsMock.cpp" -o "$T/obj/FatFsMock.o"
join
tobjs+=("$T/obj/oled_fonts.o")
for t in "$SRC"/tests/*_gtest.cpp; do
  n="$(basename "$t" .cpp)"
  bg $CXX -std=gnu++14 "${TFLAGS[@]}" "$t" "$T/obj/FatFsMock.o" "${tobjs[@]}" \
    -lgtest_main -lgtest -pthread -o "$T/$n"
done
join
for t in "$SRC"/tests/*_gtest.cpp; do test -x "$T/$(basename "$t" .cpp)"; done
echo "build.sh: done"
