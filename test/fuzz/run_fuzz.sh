#!/bin/bash
# Builds the fuzz harnesses with libFuzzer, AddressSanitizer and UBSan, and
# fuzzes each for a fixed time. See docs/testing.md, "Fuzzing".
#
# Usage: test/fuzz/run_fuzz.sh [seconds per harness] [harness ...]
#   seconds   default 60
#   harness   decoder, bus or both (default)
#
# Needs a clang with libFuzzer: Linux's clang has it; Apple's doesn't, so on
# macOS use Homebrew's: CC="$(brew --prefix llvm)/bin/clang" test/fuzz/run_fuzz.sh
#
# Everything it writes is under test/fuzz/out/ (ignored by git):
#   build/     the harness binaries
#   seeds/     inputs made from test/samples/ and test/frames/ on each run
#   corpus/    inputs the fuzzer found that reach new code, kept between runs
#   findings/  an input that crashed or hung, as <harness>-crash-<hash> etc.
#
# Exits non-zero if any harness found something. To reproduce a finding, run
# the harness on its file: test/fuzz/out/build/fuzz_decoder <file>

set -euo pipefail
cd "$(dirname "$0")/.."   # test/

SECONDS_PER_HARNESS=${1:-60}
shift || true
HARNESSES=("$@")
if [ ${#HARNESSES[@]} -eq 0 ]; then
    HARNESSES=(decoder bus)
fi
CC=${CC:-clang}

OUT=fuzz/out
mkdir -p "$OUT/build" "$OUT/findings"
python3 -I fuzz/make_seeds.py "$OUT/seeds"

SRCS=(
    fuzz/fuzz_common.c decoder_mocks.c
    log_capture.c unknown_buffer_stub.c nvs_stub.c ../main/nvs_settings.c
    ../main/message_decoder.c ../main/framing.c ../main/lighting_colors.c
    ../main/channel_states.c ../main/filter_pump_type.c ../main/pump_telemetry.c
)
# UBSan only warns by default; -fno-sanitize-recover makes it a finding.
CFLAGS=(
    -g -O1 -fno-omit-frame-pointer -fno-common
    -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
    -I. -I..
)

FOUND=()
for h in "${HARNESSES[@]}"; do
    echo "========================================"
    echo "  Fuzzing: $h for ${SECONDS_PER_HARNESS}s"
    echo "========================================"
    "$CC" "${CFLAGS[@]}" -o "$OUT/build/fuzz_$h" "fuzz/fuzz_$h.c" "${SRCS[@]}"
    mkdir -p "$OUT/corpus/$h"
    # New inputs go to the first directory (corpus); seeds are only read.
    # -timeout reports an input taking over 5 s as a hang.
    if ! "$OUT/build/fuzz_$h" \
            -max_total_time="$SECONDS_PER_HARNESS" -timeout=5 -rss_limit_mb=2048 \
            -max_len=4096 -print_final_stats=1 \
            -artifact_prefix="$OUT/findings/$h-" \
            "$OUT/corpus/$h" "$OUT/seeds"; then
        FOUND+=("$h")
    fi
done

echo "========================================"
if [ ${#FOUND[@]} -gt 0 ]; then
    echo "  Findings from: ${FOUND[*]} (see test/fuzz/out/findings/)"
    echo "========================================"
    exit 1
fi
echo "  No findings"
echo "========================================"
