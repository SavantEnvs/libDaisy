#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# Upstream's gtest unit suite (tests/*_gtest.cpp), built by mayhem/build.sh into build-tests/.
# Each binary asserts known values (MIDI parse results, FIFO/stack contents, WAV headers written
# through the FatFs mock, menu/UI state, ...). Counts come from gtest's summary lines; a binary that
# is missing, exits non-zero or prints no summary counts as a failure.
T="$SRC/build-tests"
shopt -s nullglob
srcs=("$SRC"/tests/*_gtest.cpp)
if [ "${#srcs[@]}" -eq 0 ]; then echo "test.sh: no tests/*_gtest.cpp" >&2; emit_ctrf gtest 0 1 0; exit 1; fi
passed=0 failed=0 skipped=0
for s in "${srcs[@]}"; do
  n="$(basename "$s" .cpp)"
  if [ ! -x "$T/$n" ]; then
    echo "test.sh: $T/$n missing (build.sh should have built it)" >&2
    failed=$((failed + 1)); continue
  fi
  out="$("$T/$n" 2>&1)"; rc=$?
  p="$(printf '%s\n' "$out" | sed -n 's/^\[  PASSED  \] \([0-9]*\) test.*/\1/p' | tail -1)"
  f="$(printf '%s\n' "$out" | sed -n 's/^\[  FAILED  \] \([0-9]*\) test.*listed below.*/\1/p' | tail -1)"
  k="$(printf '%s\n' "$out" | sed -n 's/^\[  SKIPPED \] \([0-9]*\) test.*/\1/p' | tail -1)"
  ran="$(printf '%s\n' "$out" | sed -n 's/^\[==========\] \([0-9]*\) tests\{0,1\} from .* ran\..*/\1/p' | tail -1)"
  p="${p:-0}" f="${f:-0}" k="${k:-0}"
  if [ -z "$ran" ] || [ "$ran" -eq 0 ] || { [ "$rc" -ne 0 ] && [ "$f" -eq 0 ]; }; then
    echo "test.sh: $n exited $rc without a valid gtest summary" >&2
    f=$((f + 1))
  fi
  [ "$f" -gt 0 ] && printf '%s\n' "$out" | grep -E '^\[  FAILED  \]|Failure' >&2
  echo "test.sh: $n passed=$p failed=$f skipped=$k"
  passed=$((passed + p)); failed=$((failed + f)); skipped=$((skipped + k))
done
emit_ctrf gtest "$passed" "$failed" "$skipped"
