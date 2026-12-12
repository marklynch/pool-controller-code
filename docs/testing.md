# Tests

Everything here runs on the host — no ESP32 required. The suite has two halves:

- **Unit tests** — each `test/test_*.c` is compiled against the module it names (`test_foo.c` builds with `../main/foo.c`) and run directly.
- **Replay tests** — captured bus logs are fed back through `message_decoder.c` and the decoder's output is diffed against what the capture recorded. Each `RX MSG: <hex>` line in a sample is passed to `decode_message()`, and the resulting ESP_LOG output is compared with the `MSG_DECODER:` lines that follow it in the file (timestamps ignored). This catches behaviour drift between a captured trace and the current decoder.

## Running

```bash
bash test/run_tests.sh
```

Builds and runs every `test/test_*.c` (except the skip list — see the top of `run_tests.sh`), then replays every `*.txt` under `test/samples/`.

### With sanitizers

```bash
SANITIZE=1 bash test/run_tests.sh
```

Builds the same suite with AddressSanitizer and UndefinedBehaviorSanitizer (`-fsanitize=address,undefined`). Every unit test, framing golden and replayed frame then also checks memory safety. An out-of-bounds read or write, a use after free, or undefined arithmetic (such as `data[i] << 24` with a byte of `0x80` or more, which shifts into an `int`'s sign bit) stops the test with a report naming the file and line, and the suite fails. An ordinary build can't catch these: a read past the end of a payload just returns whatever byte comes next, on the host and on the ESP32 alike.

CI runs both, the plain suite first. On Linux, ASan also reports memory leaks when each test exits; macOS doesn't support leak checking, so a leak shows up only in CI or a Linux container. The sanitized run takes about twice as long (around 8 s rather than 4 s, most of it compiling).

From VS Code inside the devcontainer: **Cmd+Shift+P → "Tasks: Run Task"** lists:

- **Run Tests** — full suite (unit + replay).
- **Replay: all samples** — just the replay step.
- **Replay: bless all samples** — rewrite expected output in every sample using the current decoder's output. Use after intentional decoder/logging changes, then review `git diff test/samples/` before committing.
- **Replay: single file** / **Replay: bless single file** — same but prompted for a single path.
- **Framing: run** — exercise the sliding-window frame parser against the goldens in `test/frames/`.
- **Framing: bless goldens** — regenerate `test/frames/*_output.txt` from the current parser. Use after intentional framing changes, then review `git diff test/frames/` before committing.

## Fuzzing

`test/fuzz/` holds two [libFuzzer](https://llvm.org/docs/LibFuzzer.html) harnesses that feed the decoder millions of generated inputs, built with AddressSanitizer and UBSan. A fuzzer is coverage-guided: it keeps any mutated input that reaches code no earlier input did, and mutates further from there, so it works its way into each handler's length checks and value tables instead of guessing blindly. The tests above check the frames someone captured; fuzzing finds the ones nobody did.

- **`fuzz_decoder.c`** reads its input as consecutive frames and repairs whatever the framing layer would reject: start and end bytes, frame type, LEN and both checksums. Every input reaches a handler.
- **`fuzz_bus.c`** feeds its input through `framing.c` in UART-sized chunks, exactly as the bus task does, and decodes every frame it accepts. It tests the resync and length handling against malformed streams.

Both decode each frame from a heap copy of exactly its length, so a read one byte past the end is reported (the bus task's larger stack buffer would hide it). State is reset between inputs, so a finding reproduces from its input alone, but frames within one input share it, as on the device.

```bash
test/fuzz/run_fuzz.sh            # both harnesses, 60 s each
test/fuzz/run_fuzz.sh 600 bus    # one harness, 10 minutes
```

It needs a clang with libFuzzer. Linux's has it; Apple's doesn't, so on macOS use Homebrew's LLVM (`CC="$(brew --prefix llvm)/bin/clang" test/fuzz/run_fuzz.sh`) or run it in a Linux container. Everything it writes goes under `test/fuzz/out/` (ignored by git). The seeds are made on each run from `test/samples/` and `test/frames/` (`make_seeds.py`), and the corpus of inputs it discovers is kept between runs.

When it finds something, it stops with the sanitizer's report and saves the input as `test/fuzz/out/findings/<harness>-crash-<hash>` (or `timeout-`, `oom-`). To reproduce it, run the harness on that file: `test/fuzz/out/build/fuzz_decoder test/fuzz/out/findings/decoder-crash-…`. Fix the bug, then add the frame to `test/samples/` (see below) so the replay test, which CI runs under the sanitizers too, guards against it coming back. `samples/serial_number_high_byte.txt` is the first.

CI (`.github/workflows/fuzz.yml`) fuzzes each harness for 2 minutes on PRs that touch the decoder, framing or harnesses, and for 15 minutes weekly, carrying the corpus over between runs. A finding fails the run and is uploaded as an artifact.

Fuzzing finds crashes, memory errors, undefined behaviour and hangs, not wrong decodes: a frame decoded into a plausible but incorrect value passes.

## Adding a regression sample

1. Capture bus traffic into a log file (e.g. via the TCP debug port or `idf.py monitor`).
2. Drop the file into `test/samples/`.
3. Run **Replay: bless single file** against it — this normalises the expected output to the current decoder.
4. Review with `git diff`, then commit. The file is now a regression test.

## Adding a unit test

Name the file after the module it exercises — `test_foo.c` is compiled with `../main/foo.c` automatically, no build config to edit. Follow the existing pattern in `test/test_message_decoder.c`:

```c
void test_my_feature(void)
{
    // Setup
    memset(&test_pool_state, 0, sizeof(test_pool_state));
    test_ctx.pool_state = &test_pool_state;
    test_ctx.enable_mqtt = false;

    // Create test message
    uint8_t msg[] = { /* your message bytes */ };

    // Execute
    bool result = decode_message(msg, sizeof(msg), &test_ctx);

    // Assert
    TEST_ASSERT(result, "Message should be decoded");
    TEST_ASSERT(test_pool_state.some_field == expected_value, "Field should match");
}
```

Then call it from `main()`.

`run_tests.sh` has a `SKIP_LIST` at the top for tests broken by upstream API drift. Entries there are tech debt — re-enable each one once its test matches the current interfaces, rather than leaving it excluded permanently.

## Mocking

`test/` supplies mock headers for FreeRTOS and ESP-IDF logging, which is what lets the decoder compile and run without the toolchain:

- `xTaskGetTickCount()` — returns a fixed value
- `xSemaphoreTake()` / `xSemaphoreGive()` — no-ops that always succeed
- `mqtt_publish_*()` — empty stubs; MQTT is disabled per-test via `enable_mqtt = false`

The replay test and the fuzz harnesses share these no-op mocks in `test/decoder_mocks.c`, which includes the real headers so a changed signature fails the build. Unit tests that check what the decoder publishes keep spies of their own.

## Frame parser (sliding window) tests

The frame parser is tested separately from the decoder: each line of `test/frames/observed_error_frames.txt` (real bus captures) and `test/frames/synthetic_errors.txt` (synthetic, one per failure mode) is fed to the parser, and the ordered stream of resync events (`Resync:  <type>`) and decoded frames is diffed against the matching `--- Case N ---` block in the `*_output.txt` golden. On a mismatch the failure prints the source location as `path:line`.

The goldens are blessable from the CLI, mirroring replay:

```bash
cd test
gcc -I. -I.. -o run_framing test_framing.c log_capture.c && ./run_framing --bless; rm -f run_framing
```

After blessing, review `git diff test/frames/` — the diff is the exact record of how parser behaviour changed.

## Improving "Unhandled" message logging

When the decoder gains support for a previously-unknown command, replaying old samples surfaces it as a mismatch (e.g. `Unhandled CMD=0xXX` → real decode). Bless the affected samples and the diff in git is the exact documentation of what improved.
