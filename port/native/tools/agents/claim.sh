#!/usr/bin/env bash
# claim.sh: claim an issue for yourself (AGENTS.md "The loop", step 2). Assigns you, moves its card on the board to
# "In progress" and makes the branch <owner>/<ID> from the default branch, ID being the issue title's prefix
# ("L-ARM.1: ..." -> L-ARM.1). Refuses an issue that is assigned to someone else or labelled needs-owner.
#   port/native/tools/agents/claim.sh ISSUE-NUMBER
#   PICONET_PROJECT_OWNER, PICONET_PROJECT_NUMBER: the board (default: the repository's owner, project 1)
#   PICONET_REMOTE: the remote to branch from (default origin)
# Needs gh, logged in with the repo scope; the project scope for the board (without it the card stays).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
[[ $# -eq 1 && $1 =~ ^[0-9]+$ ]] || { echo "usage: claim.sh ISSUE-NUMBER" >&2; exit 2; }
n=$1
remote=${PICONET_REMOTE:-origin}

me=$(gh api user --jq .login)
repo=$(gh repo view --json nameWithOwner --jq .nameWithOwner)
title=$(gh issue view "$n" --json title --jq .title)
assignees=$(gh issue view "$n" --json assignees --jq '[.assignees[].login] | join(",")')
labels=$(gh issue view "$n" --json labels --jq '[.labels[].name] | join(",")')

id=${title%%:*}
[[ $id != "$title" && $id =~ ^[A-Z][A-Za-z0-9.-]*$ ]] || { echo "claim: #$n's title has no ID prefix ('L-ARM.1: ...')" >&2; exit 1; }
[[ ,$labels, == *,needs-owner,* ]] && { echo "claim: #$n is labelled needs-owner: a product choice is open" >&2; exit 1; }
if [[ -n $assignees && ,$assignees, != *,$me,* ]]; then
  echo "claim: #$n is taken by $assignees" >&2; exit 1
fi

branch="$(tr '[:upper:]' '[:lower:]' <<<"$me")/$id"
git fetch -q "$remote"
base=$(git symbolic-ref --short "refs/remotes/$remote/HEAD" 2>/dev/null || echo "$remote/main")
if git show-ref -q --verify "refs/heads/$branch"; then
  echo "claim: branch $branch exists already: switching to it"
  git switch -q "$branch"
else
  git switch -q -c "$branch" "$base"
fi

gh issue edit "$n" --add-assignee "$me" >/dev/null
echo "claim: #$n ($id) assigned to $me, branch $branch from $base"

owner=${PICONET_PROJECT_OWNER:-${repo%%/*}}
num=${PICONET_PROJECT_NUMBER:-1}
url="https://github.com/$repo/issues/$n"
if ! item=$(gh project item-add "$num" --owner "$owner" --url "$url" --format json --jq .id 2>/dev/null); then
  echo "claim: board $owner/$num not reachable (project scope?): card left where it was"; exit 0
fi
pid=$(gh project view "$num" --owner "$owner" --format json --jq .id)
field=$(gh project field-list "$num" --owner "$owner" --format json \
  --jq '.fields[] | select(.name=="Status") | .id')
opt=$(gh project field-list "$num" --owner "$owner" --format json \
  --jq '.fields[] | select(.name=="Status") | .options[] | select(.name=="In progress") | .id')
gh project item-edit --id "$item" --project-id "$pid" --field-id "$field" --single-select-option-id "$opt" >/dev/null
echo "claim: card moved to In progress on $owner/projects/$num"
