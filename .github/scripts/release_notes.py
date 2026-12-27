"""Print a release's section of CHANGELOG.md, to use as its release notes.

    python3 .github/scripts/release_notes.py v1.2.3 > notes.md

Run by .github/workflows/build.yml when a v* tag is built. The section is the
one under "## [1.2.3]"; its own heading is left out, since the release is
already titled with the version, and so are subheadings with no entries. Exits
non-zero, with a GitHub error annotation, if the section is missing or has no
entries.
"""

from __future__ import annotations

import sys
from pathlib import Path

CHANGELOG = Path(__file__).resolve().parents[2] / "CHANGELOG.md"


def release_notes(changelog: str, version: str) -> str | None:
    """Return the entries under "## [version]", or None if there is no such heading."""
    found = False
    notes: list[str] = []
    subheading = None  # Held back until an entry follows it
    for line in changelog.splitlines():
        if line.startswith("## "):
            if found:
                break
            found = line.startswith(f"## [{version}]")
        elif found and line.startswith("### "):
            subheading = line
        elif found and line.strip():
            if subheading:
                notes += ([""] if notes else []) + [subheading]
                subheading = None
            notes.append(line)
    return "\n".join(notes) if found else None


def main() -> int:
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <tag>", file=sys.stderr)
        return 2
    version = sys.argv[1].removeprefix("v")
    notes = release_notes(CHANGELOG.read_text(encoding="utf-8"), version)
    if not notes:
        problem = "has no entries" if notes == "" else "is missing"
        print(f"::error::CHANGELOG.md: the '## [{version}]' section {problem}", file=sys.stderr)
        return 1
    print(notes)
    return 0


if __name__ == "__main__":
    sys.exit(main())
