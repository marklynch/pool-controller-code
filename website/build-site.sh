#!/usr/bin/env bash
#
# Assemble the poolcontrol.io site: the home page at the root, and the web
# installer under install/ — its page, one manifest and firmware binary per
# offered release, and a versions.json index it reads to build its version
# picker.
#
#   ./website/build-site.sh --out site                   # latest 5 releases
#   ./website/build-site.sh --out site --limit 2
#   ./website/build-site.sh --out site --bin build/x.bin --version dev
#
# Used by both .github/workflows/website.yml and website/preview.sh, so what
# you preview locally is exactly what gets deployed.
set -euo pipefail

REPO="${REPO:-marklynch/pool-controller-code}"
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LIMIT=5
OUT=""
LOCAL_BIN=""
LOCAL_VERSION=""

# ESP Web Tools is vendored into the site rather than loaded from a CDN. The
# page holds a live Web Serial port and writes a full flash image, so whatever
# JavaScript it loads decides which bytes reach the device — that code must be
# pinned and verified, not resolved at page load from a third-party origin.
#
# Its exact version is pinned in package.json, and package-lock.json holds the
# npm registry's published integrity hash for it. npm ci refuses a tarball
# that doesn't match, so a tampered download or a compromised registry fails
# the build rather than shipping. --ignore-scripts keeps any package's install
# scripts from running. Dependabot proposes upgrades (package.json and the
# lock hash together); re-test flashing on real hardware before merging one.

while [ $# -gt 0 ]; do
  case "$1" in
    --out) OUT="$2"; shift 2 ;;
    --limit) LIMIT="$2"; shift 2 ;;
    --bin) LOCAL_BIN="$2"; shift 2 ;;
    --version) LOCAL_VERSION="$2"; shift 2 ;;
    -h|--help) sed -n '2,13p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 1 ;;
  esac
done

[ -n "$OUT" ] || { echo "--out is required" >&2; exit 1; }

# public/ is copied whole, so refuse files git doesn't track: CI publishes only
# what's committed, and a local preview should show the same site. Ignored
# files count too (no --exclude-standard), since cp would copy a .DS_Store just
# the same. Staged files pass, so a new page can be previewed before commit.
UNTRACKED=$(git -C "$SRC" ls-files --others -- public)
if [ -n "$UNTRACKED" ]; then
  echo "untracked files in website/public/ — git add or delete them:" >&2
  printf '%s\n' "$UNTRACKED" | sed 's/^/  website\//' >&2
  exit 1
fi

rm -rf "$OUT"
# The static files in public/ are the site as-is; everything below adds the
# generated parts. Everything installer-related lives under install/.
mkdir -p "$OUT"
cp -R "$SRC/public/." "$OUT/"
INSTALL="$OUT/install"

# Collected as "tag<TAB>published" lines, newest first.
SELECTED=""

if [ -n "$LOCAL_BIN" ]; then
  [ -f "$LOCAL_BIN" ] || { echo "no such file: $LOCAL_BIN" >&2; exit 1; }
  VERSION="${LOCAL_VERSION:-local}"
  cp "$LOCAL_BIN" "$INSTALL/pool-controller-full-${VERSION}.bin"
  SELECTED="${VERSION}	"
else
  command -v gh >/dev/null || {
    echo "gh CLI not found — install it, or pass --bin <path> for a local build." >&2
    exit 1
  }

  # Over-fetch: drafts, prereleases and any release predating the merged
  # full-flash asset are skipped, and we still want LIMIT usable ones.
  CANDIDATES=$(gh release list --repo "$REPO" --limit $((LIMIT * 3)) \
    --json tagName,publishedAt,isDraft,isPrerelease \
    -q '.[] | select(.isDraft == false and .isPrerelease == false)
        | "\(.tagName)\t\(.publishedAt)"')

  count=0
  while IFS=$'\t' read -r tag published; do
    [ -n "$tag" ] || continue
    [ "$count" -lt "$LIMIT" ] || break
    binary="pool-controller-full-${tag}.bin"
    if gh release download "$tag" --repo "$REPO" --pattern "$binary" --dir "$INSTALL" 2>/dev/null; then
      SELECTED="${SELECTED}${tag}	${published}"$'\n'
      count=$((count + 1))
      echo "  + ${tag} ($(du -h "$INSTALL/$binary" | cut -f1))"
    else
      echo "  - ${tag} skipped (no ${binary})" >&2
    fi
  done <<< "$CANDIDATES"

  [ "$count" -gt 0 ] || { echo "no releases with a full-flash binary found" >&2; exit 1; }
fi

# One manifest per version. ESP Web Tools reads the manifest at click time, so
# the page just swaps the button's manifest attribute when the picker changes.
while IFS=$'\t' read -r tag published; do
  [ -n "$tag" ] || continue
  sed -e "s|__VERSION__|${tag}|g" \
      -e "s|__BINARY__|pool-controller-full-${tag}.bin|g" \
      "$SRC/manifest.template.json" > "$INSTALL/manifest-${tag}.json"
  if grep -q '__VERSION__\|__BINARY__' "$INSTALL/manifest-${tag}.json"; then
    echo "manifest-${tag}.json still contains unsubstituted placeholders" >&2
    exit 1
  fi
  test -s "$INSTALL/pool-controller-full-${tag}.bin"
done <<< "$SELECTED"

LATEST=$(printf '%s' "$SELECTED" | head -n1 | cut -f1)

REPO="$REPO" LATEST="$LATEST" SELECTED="$SELECTED" OUT="$INSTALL" python3 - <<'PY'
import json, os

repo = os.environ["REPO"]
out = os.environ["OUT"]
versions = []
for line in os.environ["SELECTED"].splitlines():
    if not line.strip():
        continue
    tag, _, published = line.partition("\t")
    versions.append({
        "version": tag,
        "manifest": f"manifest-{tag}.json",
        "published": published[:10],
        "notes": f"https://github.com/{repo}/releases/tag/{tag}",
    })

with open(os.path.join(out, "versions.json"), "w") as f:
    json.dump({"latest": os.environ["LATEST"], "versions": versions}, f, indent=2)
    f.write("\n")
PY

# Kept so a direct link to manifest.json still resolves to the current release.
cp "$INSTALL/manifest-${LATEST}.json" "$INSTALL/manifest.json"

# --- Vendor ESP Web Tools ---------------------------------------------------
command -v npm >/dev/null || { echo "npm not found — install Node.js to build the site." >&2; exit 1; }
echo "Installing website dependencies (npm ci) …"
npm ci --prefix "$SRC" --ignore-scripts --no-audit --no-fund --loglevel=error
EWT="$SRC/node_modules/esp-web-tools"
EWT_VERSION=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$EWT/package.json")

mkdir -p "$INSTALL/ewt"
cp -R "$EWT/dist/web/." "$INSTALL/ewt/"
# The page loads this entry point; the rest are its lazily imported chunks.
test -s "$INSTALL/ewt/install-button.js"
echo "  vendored esp-web-tools ${EWT_VERSION} (integrity verified by npm ci)"

echo "Built $OUT — latest ${LATEST}, $(grep -c '"version"' "$INSTALL/versions.json") version(s)."
