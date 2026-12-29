# Made by AI
# Puts what linux.sh made in the branch linux-build. That branch only ever has the newest, so it stays small.
[ -d made ] || exit 0
from="$(git config --get remote.origin.url)"
key="$(git config --get http.https://github.com/.extraheader)"
cd made || exit 1
git init -q -b linux-build
git config user.name "github-actions[bot]"
git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
git add -A
git commit -q -m "Built from $GITHUB_SHA"
git -c http.https://github.com/.extraheader="$key" push -q -f "$from" linux-build
