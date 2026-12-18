#!/bin/bash
# fetch-reviews.sh OUT [SINCE]: every review on tanvanman/TADR whose body carries <!-- tadr-pr -->, one JSON
# object a line ({pr, submitted_at, state, body}), oldest first; with SINCE (YYYY-MM-DD), only the newer ones,
# read from the pull requests updated since (a review updates its pull request). Prints how many it wrote.
# Needs `gh`, signed in to any GitHub account, and python3; it only reads. On Windows: fetch-reviews.ps1.
set -euo pipefail
OUT=${1:?usage: fetch-reviews.sh OUT [SINCE]}
SINCE=${2:-0000-00-00}
REPO=tanvanman/TADR
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
for n in $(gh api --paginate "repos/$REPO/pulls?state=all&per_page=100" --jq ".[] | select(.updated_at > \"$SINCE\") | .number"); do
  gh api --paginate "repos/$REPO/pulls/$n/reviews" \
    --jq ".[] | select(.body | contains(\"<!-- tadr-pr -->\")) | select(.submitted_at > \"$SINCE\")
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
