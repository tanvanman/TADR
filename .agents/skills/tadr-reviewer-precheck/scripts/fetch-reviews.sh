#!/bin/bash
# fetch-reviews.sh OUT [SINCE]: every review the automated reviewer posted on tanvanman/TADR, one JSON object
# a line ({pr, submitted_at, state, body}), oldest first; with SINCE (YYYY-MM-DD), only the newer ones, read
# from the pull requests updated since (a review updates its pull request). Prints how many it wrote.
# Needs `gh`, signed in to any GitHub account, and python3; it only reads. On Windows: fetch-reviews.ps1.
#
# Anyone may review a public pull request, and an agent turns these bodies into rules, so the author decides
# what is kept: the maintainer's account, whose reviews start with the marker when the reviewer wrote them.
# The account is named by its id, which stays with it; a login can be given up and taken by someone else.
set -euo pipefail
OUT=${1:?usage: fetch-reviews.sh OUT [SINCE]}
SINCE=${2:-0000-00-00}
REPO=tanvanman/TADR
REVIEWER_ID=146598839   # tanvanman
[[ $SINCE =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] || { echo "SINCE is a date, YYYY-MM-DD, not: $SINCE" >&2; exit 2; }
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
# Assigned first: a failure inside the loop's own $(...) would end as "0 reviews", which reads as up to date.
prs=$(gh api --paginate "repos/$REPO/pulls?state=all&per_page=100" --jq ".[] | select(.updated_at > \"$SINCE\") | .number")
for n in $prs; do
  gh api --paginate "repos/$REPO/pulls/$n/reviews" \
    --jq ".[] | select(.user.id == $REVIEWER_ID and (.body | startswith(\"<!-- tadr-pr -->\")) and .submitted_at > \"$SINCE\")
          | {pr: $n, submitted_at, state, body} | tojson" >> "$tmp"
done
python3 -c '
import json, sys
rows = sorted((json.loads(l) for l in open(sys.argv[1]) if l.strip()), key=lambda r: r["submitted_at"])
with open(sys.argv[2], "w", encoding="utf-8") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")
span = ", %s to %s" % (rows[0]["submitted_at"][:10], rows[-1]["submitted_at"][:10]) if rows else ""
print("%d reviews%s" % (len(rows), span))
' "$tmp" "$OUT"
