#!/bin/bash
# Auto-discovers and runs all test_*.c files in this directory.
# Convention: test_foo.c is compiled with ../main/foo.c (plus log_capture.c).
# test_replay.c is handled separately at the end — it replays sample logs
# under ./samples/ through message_decoder.

set -euo pipefail
cd "$(dirname "$0")"

SHARED=(log_capture.c unknown_buffer_stub.c nvs_stub.c ../main/nvs_settings.c)

# SANITIZE=1 builds every test with AddressSanitizer and UndefinedBehavior-
# Sanitizer, so an out-of-bounds read or write, a use after free, or
# undefined arithmetic (such as shifting a byte into an int's sign bit) stops
# the test with a report naming the line. UBSan only warns by default;
# -fno-sanitize-recover makes it fail the test. -g and the frame pointer
# make the reports name files and lines. On macOS, -g also writes a .dSYM
# folder next to each binary, removed with it.
SAN_CFLAGS=()
if [ "${SANITIZE:-0}" = "1" ]; then
    SAN_CFLAGS=(-fsanitize=address,undefined -fno-sanitize-recover=undefined -g -fno-omit-frame-pointer)
fi
PASS=0
FAIL=0
ERRORS=()
SKIPPED=()

# Tests that are currently broken from upstream API drift. Re-enable each
# entry once the test has been updated to match the current decoder/state
# interfaces. Keep this list small — entries here are tech debt, not
# permanent exclusions.
SKIP_LIST=(
)

is_skipped() {
    local needle="$1"
    if [ ${#SKIP_LIST[@]} -eq 0 ]; then return 1; fi
    for s in "${SKIP_LIST[@]}"; do
        if [ "$s" = "$needle" ]; then return 0; fi
    done
    return 1
}

for test_src in test_*.c; do
    if [ "$test_src" = "test_replay.c" ] || [ "$test_src" = "test_framing.c" ]; then
        continue
    fi
    if is_skipped "$test_src"; then
        SKIPPED+=("$test_src")
        continue
    fi

    module="${test_src#test_}"
    module="${module%.c}"
    main_src="../main/${module}.c"
    binary="./run_${module}"

    # message_decoder.c shares its data/discovery packet classification
    # with framing.c - link it in for that one module. The lighting color
    # name table lives in lighting_colors.c, and the channel state name table
    # in channel_states.c; both are needed by message_decoder and
    # mqtt_commands, which builds its frames with framing.c too.
    # message_decoder also feeds filter_pump_type.c. The MQTT modules format
    # their topics with mqtt_topic.c.
    extra_srcs=()
    extra_cflags=()
    if [ "$module" = "message_decoder" ]; then
        extra_srcs=(../main/framing.c ../main/lighting_colors.c ../main/channel_states.c ../main/filter_pump_type.c ../main/pump_telemetry.c)
    elif [ "$module" = "mqtt_commands" ]; then
        extra_srcs=(../main/framing.c ../main/mqtt_topic.c ../main/lighting_colors.c ../main/channel_states.c)
    elif [ "$module" = "web_auth" ]; then
        extra_srcs=(pbkdf2_stub.c)
    elif [ "$module" = "mqtt_publish" ] || [ "$module" = "mqtt_discovery" ]; then
        extra_srcs=(../main/mqtt_topic.c)
        # Strip the publishers the test doesn't call, and with them their
        # cJSON and discovery references. Apple's linker spells it -dead_strip.
        if [ "$(uname)" = "Darwin" ]; then
            strip_flag=-Wl,-dead_strip
        else
            strip_flag=-Wl,--gc-sections
        fi
        extra_cflags=(-Werror=implicit-function-declaration -ffunction-sections -fdata-sections "$strip_flag")
    fi

    echo "========================================"
    echo "  Compiling: $test_src"
    echo "========================================"

    if gcc -fno-common -I. -I.. ${SAN_CFLAGS[@]+"${SAN_CFLAGS[@]}"} ${extra_cflags[@]+"${extra_cflags[@]}"} -o "$binary" "$test_src" "$main_src" ${extra_srcs[@]+"${extra_srcs[@]}"} "${SHARED[@]}" 2>&1; then
        if "$binary"; then
            PASS=$((PASS + 1))
        else
            FAIL=$((FAIL + 1))
            ERRORS+=("$test_src (test failures)")
        fi
        rm -rf "$binary" "$binary.dSYM"
    else
        FAIL=$((FAIL + 1))
        ERRORS+=("$test_src (compile error)")
    fi
done

# Run framing tests.
if [ -f test_framing.c ]; then
    echo "========================================"
    echo "  Compiling: test_framing.c"
    echo "========================================"

    if gcc -fno-common -I. -I.. ${SAN_CFLAGS[@]+"${SAN_CFLAGS[@]}"} -o ./run_framing test_framing.c "${SHARED[@]}" 2>&1; then
        if ./run_framing; then
            PASS=$((PASS + 1))
        else
            FAIL=$((FAIL + 1))
            ERRORS+=("test_framing.c (framing failures)")
        fi
        rm -rf ./run_framing ./run_framing.dSYM
    else
        FAIL=$((FAIL + 1))
        ERRORS+=("test_framing.c (compile error)")
    fi
fi

# Replay sample logs through the real decoder.
if [ -f test_replay.c ]; then
    echo "========================================"
    echo "  Compiling: test_replay.c"
    echo "========================================"

    if gcc -fno-common -Werror=override-init -I. -I.. ${SAN_CFLAGS[@]+"${SAN_CFLAGS[@]}"} -o ./run_replay test_replay.c decoder_mocks.c ../main/message_decoder.c ../main/framing.c ../main/lighting_colors.c ../main/channel_states.c ../main/filter_pump_type.c ../main/pump_telemetry.c "${SHARED[@]}" 2>&1; then
        if ./run_replay; then
            PASS=$((PASS + 1))
        else
            FAIL=$((FAIL + 1))
            ERRORS+=("test_replay.c (replay mismatches)")
        fi
        rm -rf ./run_replay ./run_replay.dSYM
    else
        FAIL=$((FAIL + 1))
        ERRORS+=("test_replay.c (compile error)")
    fi
fi

echo ""
echo "========================================"
echo "  Overall: $PASS suite(s) passed, $FAIL failed"
if [ ${#ERRORS[@]} -gt 0 ]; then
    for e in "${ERRORS[@]}"; do
        echo "  FAILED: $e"
    done
fi
if [ ${#SKIPPED[@]} -gt 0 ]; then
    for s in "${SKIPPED[@]}"; do
        echo "  SKIPPED: $s (see SKIP_LIST in run_tests.sh)"
    done
fi
echo "========================================"

[ $FAIL -eq 0 ]
