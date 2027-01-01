#!/bin/bash
# Publish the current package version to the GitHub Pages APT repository.
#
#   bash tools/publish_repo.sh
#
# Builds the flat repo from dist/OTADisabler_<version>_<arch>.deb, commits it to
# the gh-pages branch and pushes. After that, Irisin / Sileo / Zebra can add
#   https://h1ddenadm1n.github.io/OTADisabler-iOS27/
# as a source. Requires the deb to be built first (bash tools/build.sh).
set -e
set -o pipefail

cd "$(dirname "$0")/.."

VERSION="$(awk '/^Version:/{print $2}' package/DEBIAN/control)"
ARCH="$(awk '/^Architecture:/{print $2}' package/DEBIAN/control)"
DEB="dist/OTADisabler_${VERSION}_${ARCH}.deb"
if [ ! -f "$DEB" ]; then
  echo "missing $DEB - run: bash tools/build.sh" >&2
  exit 1
fi

SITE=".repo-site"
WT=".gh-pages"
rm -rf "$SITE"
python tools/mkrepo.py "$SITE" "$DEB"

if ! git show-ref --verify --quiet refs/heads/gh-pages; then
  git fetch origin gh-pages:gh-pages >/dev/null 2>&1 || true
fi
git worktree remove --force "$WT" >/dev/null 2>&1 || true
rm -rf "$WT"
git worktree prune
if git show-ref --verify --quiet refs/heads/gh-pages; then
  git worktree add -f "$WT" gh-pages >/dev/null
else
  git worktree add -f --orphan -b gh-pages "$WT" >/dev/null
fi

# replace the whole site content (keep the worktree .git file)
shopt -s dotglob nullglob
for f in "$WT"/*; do
  [ "$(basename "$f")" = ".git" ] && continue
  rm -rf -- "$f"
done
shopt -u dotglob nullglob
cp -a "$SITE"/. "$WT"/

(
  cd "$WT"
  git add -A
  if git diff --cached --quiet; then
    echo "repo already up to date ($VERSION)"
  else
    git commit -q -m "repo: publish OTADisabler ${VERSION}"
    git push origin gh-pages
  fi
)
echo "Published OTADisabler ${VERSION} to gh-pages."
