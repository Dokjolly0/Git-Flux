#!/usr/bin/env bash
# Creates a test repository for GitFlux's History Cleanup (git-filter-repo plugin).
#
#   <base>/repo        working repository, branch main (+ feature, tags v1.0 and v1.1)
#   <base>/remote.git  bare remote, configured as "origin" with main and feature pushed
#
# History (main):
#   1. README, src/, docs/, config/.env with a fake token, assets/video.bin (3 MiB)
#   2. logs/*.log added
#   3. assets/video.bin deleted (still in history)
#   4. src/app.py edited, the token also copied into a comment
#   5. vendor/lib.bin (1.5 MiB) added, tag v1.0
#   6. message containing "password=hunter2", tag v1.1
# feature: 2 commits by another author on top of main
#
# Usage: scripts/dev/make_history_test_repo.sh [base dir]   (default: /tmp/gf-history-test)
set -euo pipefail

BASE="${1:-/tmp/gf-history-test}"
MARKER=".gf-history-test"

# Only ever delete a folder this script created.
if [ -e "${BASE}" ]; then
    if [ ! -f "${BASE}/${MARKER}" ]; then
        echo "✖ ${BASE} exists and was not created by this script: choose another folder." >&2
        exit 1
    fi
    rm -rf "${BASE}"
fi
mkdir -p "${BASE}"
touch "${BASE}/${MARKER}"

REPO="${BASE}/repo"
REMOTE="${BASE}/remote.git"
TOKEN="ghp_FAKEt0kenForGitFluxTests1234567890ab"

g() { git -C "${REPO}" "$@"; }
commit() { g add -A && g commit -q -m "$1"; }
as_alice() { GIT_AUTHOR_NAME="Alice" GIT_AUTHOR_EMAIL="alice@old-company.example" \
             GIT_COMMITTER_NAME="Alice" GIT_COMMITTER_EMAIL="alice@old-company.example" "$@"; }

git init -q -b main "${REPO}"
g config user.name "Test User"
g config user.email "test@gitflux.example"
g config commit.gpgsign false
g config tag.gpgsign false

# 1. Initial content
mkdir -p "${REPO}/src" "${REPO}/docs" "${REPO}/config" "${REPO}/assets"
printf '# Demo\n\nTest repository for History Cleanup.\n' > "${REPO}/README.md"
printf 'def main():\n    print("hello")\n' > "${REPO}/src/app.py"
printf 'def helper():\n    return 42\n' > "${REPO}/src/utils.py"
printf '# Guide\n\nSome documentation.\n' > "${REPO}/docs/guide.md"
printf 'API_TOKEN=%s\nDB_PASSWORD=hunter2\n' "${TOKEN}" > "${REPO}/config/.env"
head -c $((3 * 1024 * 1024)) /dev/urandom > "${REPO}/assets/video.bin"
commit "Initial commit"

# 2. Logs
mkdir -p "${REPO}/logs"
for i in 1 2 3; do printf 'log line %s\n' "${i}" > "${REPO}/logs/run-${i}.log"; done
commit "Add logs"

# 3. Big file deleted (still in history)
g rm -q assets/video.bin
commit "Remove video"

# 4. Token copied into the code
printf 'def main():\n    # token: %s\n    print("hello again")\n' "${TOKEN}" > "${REPO}/src/app.py"
commit "Update app"

# 5. Another big file, release tag
mkdir -p "${REPO}/vendor"
head -c $((1536 * 1024)) /dev/urandom > "${REPO}/vendor/lib.bin"
commit "Vendor a library"
g tag -a v1.0 -m "Release 1.0"

# 6. Secret in a commit message
printf '\nMore docs.\n' >> "${REPO}/docs/guide.md"
commit "Deploy notes: password=hunter2"
g tag v1.1

# feature branch by another author
g switch -q -c feature
printf 'def feature():\n    return "new"\n' > "${REPO}/src/feature.py"
g add -A && as_alice git -C "${REPO}" commit -q -m "Add feature"
printf '\nFeature docs.\n' >> "${REPO}/docs/guide.md"
g add -A && as_alice git -C "${REPO}" commit -q -m "Document feature"
g switch -q main

# Remote "origin" with everything pushed and upstreams set
git init -q --bare -b main "${REMOTE}"
g remote add origin "${REMOTE}"
g push -q -u origin main feature
g push -q origin --tags

echo "✔ Test repository: ${REPO}"
echo "  Remote origin:   ${REMOTE}"
echo
g log --oneline --graph --all --decorate
echo
echo "Ideas to try in History Cleanup:"
echo "  - remove config/.env and logs/          (Remove files or folders)"
echo "  - remove files bigger than 1M            (assets/video.bin, vendor/lib.bin)"
echo "  - replace text ${TOKEN}"
echo "  - replace in commit messages: password=hunter2"
echo "  - fix author alice@old-company.example"
echo "  - rename tags v -> release-"
echo
echo "Check afterwards:"
echo "  git -C '${REPO}' log --all --oneline -- config/.env     # empty once removed"
echo "  git -C '${REPO}' remote -v                               # origin is back"
echo "  git -C '${REPO}' rev-parse main origin/main 2>&1         # origin/main returns after the push"
echo "  git -C '${REMOTE}' log --oneline main                    # the remote after the force push"
