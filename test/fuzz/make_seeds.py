#!/usr/bin/env python3
"""Write the fuzzers' seed inputs from the test data, one file per input.

Usage: make_seeds.py <output dir>

- Every frame in test/samples/*.txt (its "RX MSG: <hex>" line), on its own.
- Each sample file's frames run together, in pieces of up to MAX_SEQUENCE
  bytes, so the fuzzers start from real sequences: the decoder keeps state
  between frames.
- Every byte stream in test/frames/*.txt (the framing goldens: real streams
  with broken frames, and synthetic errors), skipping the *_output.txt files.

Both harnesses read the same seeds: fuzz_decoder.c reads an input as
consecutive frames, and fuzz_bus.c as the raw byte stream. A frame whose log
line masks a secret ("**") is skipped, as its bytes aren't known. Files are
named by a hash of their contents, so rerunning writes no duplicates.
"""

import hashlib
import pathlib
import re
import sys

MAX_SEQUENCE = 2048  # well inside the fuzzers' -max_len

TEST_DIR = pathlib.Path(__file__).resolve().parent.parent
RX_MSG = re.compile(r"RX MSG: (.*)$")


def parse_hex(text):
    """Bytes from space-separated hex, or None if any token isn't hex."""
    tokens = text.split()
    if not tokens or not all(re.fullmatch(r"[0-9A-Fa-f]{2}", t) for t in tokens):
        return None
    return bytes(int(t, 16) for t in tokens)


def write(out_dir, data):
    if data:
        (out_dir / hashlib.sha1(data).hexdigest()).write_bytes(data)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out_dir = pathlib.Path(sys.argv[1])
    out_dir.mkdir(parents=True, exist_ok=True)

    for path in sorted((TEST_DIR / "samples").glob("*.txt")):
        sequence = b""
        for line in path.read_text(errors="replace").splitlines():
            m = RX_MSG.search(line)
            frame = parse_hex(m.group(1)) if m else None
            if frame is None:
                continue
            write(out_dir, frame)
            if len(sequence) + len(frame) > MAX_SEQUENCE:
                write(out_dir, sequence)
                sequence = b""
            sequence += frame
        write(out_dir, sequence)

    for path in sorted((TEST_DIR / "frames").glob("*.txt")):
        if path.name.endswith("_output.txt"):
            continue
        for line in path.read_text(errors="replace").splitlines():
            if line.startswith("#"):
                continue
            stream = parse_hex(line)
            if stream is not None:
                write(out_dir, stream)

    print(f"{len(list(out_dir.iterdir()))} seed inputs in {out_dir}")


if __name__ == "__main__":
    main()
