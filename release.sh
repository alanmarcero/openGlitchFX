#!/usr/bin/env bash
#
# release.sh — publish built plugin archives and preview screenshot to the PUBLIC releases repo.
#
# Daily development and CI builds live in this private source repo (alanmarcero/openGlitchFX).
# Only built packages, checksums, release notes, and preview screenshots are published to the
# public releases repo (alanmarcero/openGlitchFX-releases).
#
# Usage: ./release.sh [vX.Y.Z]

set -euo pipefail

REPO="openGlitchFX"
SOURCE_REPO="alanmarcero/${REPO}"
RELEASE_REPO="alanmarcero/${REPO}-releases"
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
RELEASE_REPO_DIR="$PROJECT_DIR/.release-repo"

cd "$PROJECT_DIR"

detect_version() {
  if [ -f VERSION ]; then
    tr -d ' \r\n' < VERSION
    return
  fi
  if [ -f CMakeLists.txt ]; then
    python3 - <<'PY'
import re
from pathlib import Path
text = Path("CMakeLists.txt").read_text(encoding="utf-8")
m = re.search(r"project\([^)]*\bVERSION\s+([0-9]+\.[0-9]+\.[0-9]+)", text, re.S)
if not m:
    raise SystemExit(1)
print(m.group(1))
PY
    return
  fi
  return 1
}

TAG="${1:-}"
if [ -z "$TAG" ]; then
  VER="$(detect_version || true)"
  if [ -z "$VER" ]; then
    echo "ERROR: Could not detect version. Pass a tag like: ./release.sh v1.0.0" >&2
    exit 1
  fi
  TAG="v${VER#v}"
elif [[ ! "$TAG" =~ ^v ]]; then
  TAG="v$TAG"
fi

echo "==> Publishing ${REPO} ${TAG} to ${RELEASE_REPO}"

# --- Find a successful build workflow run for this tag or matching HEAD commit ---
TAG_SHA="$(git rev-parse --verify "refs/tags/${TAG}^{commit}" 2>/dev/null || true)"
RUN_ID=""
for wf in build.yml release.yml; do
  [ -f ".github/workflows/$wf" ] || continue
  RUN_ID="$(gh run list -R "$SOURCE_REPO" --workflow "$wf" --branch "$TAG" --status success --limit 1 --json databaseId --jq '.[0].databaseId // empty' 2>/dev/null || true)"
  [ -n "$RUN_ID" ] && break
  if [ -n "$TAG_SHA" ]; then
    RUN_ID="$(gh run list -R "$SOURCE_REPO" --workflow "$wf" --commit "$TAG_SHA" --status success --limit 1 --json databaseId --jq '.[0].databaseId // empty' 2>/dev/null || true)"
    [ -n "$RUN_ID" ] && break
  fi
done

if [ -z "$RUN_ID" ]; then
  echo "ERROR: No successful CI build run found on $SOURCE_REPO for $TAG${TAG_SHA:+ ($TAG_SHA)}." >&2
  echo "Push $TAG (or main) to $SOURCE_REPO and wait for build.yml to succeed before running release.sh." >&2
  exit 1
fi

STAGE_DIR="$(mktemp -d)"
trap 'rm -rf "$STAGE_DIR"' EXIT
DL_DIR="$STAGE_DIR/downloaded"
PKG_DIR="$STAGE_DIR/packages"
mkdir -p "$DL_DIR" "$PKG_DIR"

echo "==> Downloading workflow artifacts from run ${RUN_ID}..."
gh run download "$RUN_ID" -R "$SOURCE_REPO" -D "$DL_DIR"

while IFS= read -r -d '' f; do
  cp "$f" "$PKG_DIR/"
done < <(find "$DL_DIR" -type f \( -name '*.zip' -o -name '*.tar.gz' -o -name '*.pkg' \) -print0)

shopt -s nullglob
ARCHIVES=("$PKG_DIR"/*)
shopt -u nullglob
if [ "${#ARCHIVES[@]}" -eq 0 ]; then
  echo "ERROR: No package archives (*.zip, *.tar.gz, *.pkg) found in run $RUN_ID artifacts." >&2
  exit 1
fi

# --- Ensure the releases-repo clone exists and is current ---
if [ ! -d "$RELEASE_REPO_DIR/.git" ]; then
  gh repo clone "$RELEASE_REPO" "$RELEASE_REPO_DIR"
else
  git -C "$RELEASE_REPO_DIR" pull --ff-only origin main
fi
git -C "$RELEASE_REPO_DIR" config user.name "Alan Marcero"
git -C "$RELEASE_REPO_DIR" config user.email "221119764+alanmarcero@users.noreply.github.com"

# --- Update preview screenshot in the public releases repo if available/changed ---
SHOT_SRC="$(find "$DL_DIR" -type f -name '*.png' | head -1 || true)"
if [ -z "$SHOT_SRC" ] && [ -f "$PROJECT_DIR/docs/screenshots/preview.png" ]; then
  SHOT_SRC="$PROJECT_DIR/docs/screenshots/preview.png"
fi
if [ -n "$SHOT_SRC" ] && [ -f "$SHOT_SRC" ]; then
  mkdir -p "$RELEASE_REPO_DIR/docs/screenshots"
  cp "$SHOT_SRC" "$RELEASE_REPO_DIR/docs/screenshots/preview.png"
  if [ -n "$(git -C "$RELEASE_REPO_DIR" status --porcelain docs/screenshots/preview.png)" ]; then
    git -C "$RELEASE_REPO_DIR" add docs/screenshots/preview.png
    git -C "$RELEASE_REPO_DIR" commit -q -m "docs: update preview screenshot for $TAG"
    git -C "$RELEASE_REPO_DIR" push -q origin main
    echo "==> Pushed updated preview screenshot to $RELEASE_REPO"
  fi
fi

# --- Compute checksums ---
(cd "$PKG_DIR" && shasum -a 256 -- *.zip *.tar.gz *.pkg 2>/dev/null || true) > "$PKG_DIR/SHA256SUMS.txt"
# Re-format cleanly if shasum output was empty on unmatched globs
python3 - "$PKG_DIR" <<'PY'
import hashlib, sys
from pathlib import Path
pkg = Path(sys.argv[1])
files = sorted(p for p in pkg.iterdir() if p.is_file() and p.name != "SHA256SUMS.txt")
lines = [f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files]
(pkg / "SHA256SUMS.txt").write_text("".join(lines), encoding="utf-8")
PY

# --- Build sanitized release notes ---
NOTES_FILE="$STAGE_DIR/release-notes.md"
python3 - "$PROJECT_DIR" "$REPO" "$RELEASE_REPO" "$TAG" "$NOTES_FILE" <<'PY'
import os, re, subprocess, sys
from pathlib import Path

root = Path(sys.argv[1])
repo = sys.argv[2]
rel_repo = sys.argv[3]
tag = sys.argv[4]
out = Path(sys.argv[5])
ver = tag[1:] if tag.startswith("v") else tag

body = ""
if (root / "scripts" / "release_notes.py").is_file():
    env = {**os.environ, "GITHUB_REPOSITORY": rel_repo}
    text = (root / "scripts" / "release_notes.py").read_text(encoding="utf-8")
    if "--tag" in text and "--output" in text:
        cmd = ["python3", "scripts/release_notes.py", "--tag", tag, "--output", str(out)]
        if "--repo" in text:
            cmd.extend(["--repo", rel_repo])
        subprocess.run(cmd, cwd=root, env=env, check=False)
        if out.is_file():
            body = out.read_text(encoding="utf-8")
    elif "--tag" in text:
        cmd = ["python3", "scripts/release_notes.py", "--tag", tag]
        if "--repo" in text:
            cmd.extend(["--repo", rel_repo])
        res = subprocess.run(cmd, cwd=root, env=env, text=True, capture_output=True)
        if res.returncode == 0:
            body = res.stdout
    else:
        res = subprocess.run(["python3", "scripts/release_notes.py", tag], cwd=root, env=env, text=True, capture_output=True)
        if res.returncode == 0:
            body = res.stdout
elif (root / "scripts" / "release_body.py").is_file():
    env = {**os.environ, "GITHUB_REF_NAME": tag, "GITHUB_REPOSITORY": rel_repo}
    res = subprocess.run(["python3", "scripts/release_body.py", str(out)], cwd=root, env=env, text=True, capture_output=True)
    if res.returncode == 0 and out.is_file():
        body = out.read_text(encoding="utf-8")

if not body.strip():
    for candidate in ("docs/RELEASE_NOTES.md", "docs/release-notes.md"):
        p = root / candidate
        if p.is_file():
            body = p.read_text(encoding="utf-8")
            break

if not body.strip():
    for candidate in ("CHANGELOG.md", "CHANGELOG", "CHANGES.md"):
        p = root / candidate
        if p.is_file():
            txt = p.read_text(encoding="utf-8")
            m = re.search(rf"^##+\s+\[?v?{re.escape(ver)}\]?.*$", txt, re.M)
            if m:
                rest = txt[m.end():]
                nxt = re.search(r"^##+\s+", rest, re.M)
                body = rest[:nxt.start()] if nxt else rest
            break

body = re.sub(
    rf"https://raw\.githubusercontent\.com/alanmarcero/{re.escape(repo)}/[^/\s)\]>]+/(?:docs/screenshots|assets)/[^\s)\]>]+",
    f"https://raw.githubusercontent.com/{rel_repo}/main/docs/screenshots/preview.png",
    body,
)
body = re.sub(rf"^\s*\*\*Full Changelog\*\*:.*$", "", body, flags=re.M)
private_internal = rf"https://github\.com/alanmarcero/{re.escape(repo)}/(?:blob|tree|commit|commits|compare|pull|issues|actions)/[^\s)\]>]+"
body = re.sub(rf"\[([^\]]+)\]\({private_internal}\)", r"\1", body)
body = re.sub(rf"\s*\(?{private_internal}\)?", "", body)
body = body.strip()

shot_md = f"![{repo}](https://raw.githubusercontent.com/{rel_repo}/main/docs/screenshots/preview.png)"
if shot_md not in body and "docs/screenshots/preview.png" not in body:
    body = (body + "\n\n" + shot_md).strip() if body else shot_md
out.write_text(body + "\n", encoding="utf-8")
PY

# --- Publish GitHub Release on the public releases repo ---
ASSETS=("$PKG_DIR"/*)
if gh release view "$TAG" --repo "$RELEASE_REPO" >/dev/null 2>&1; then
  echo "==> Release $TAG exists — uploading/overwriting assets"
  gh release upload "$TAG" "${ASSETS[@]}" --repo "$RELEASE_REPO" --clobber
else
  echo "==> Creating release $TAG on $RELEASE_REPO"
  gh release create "$TAG" "${ASSETS[@]}" --repo "$RELEASE_REPO"     --target main     --title "$TAG"     --notes-file "$NOTES_FILE"
fi

echo ""
echo "✓ Published $TAG to https://github.com/${RELEASE_REPO}/releases/tag/${TAG}"
