#!/bin/sh
# Whether a push or PR changes anything besides the given paths, for the CI
# jobs that build: prints code=true or code=false (append it to
# $GITHUB_OUTPUT) and lists the files that count on stderr. The workflows
# always run, so their checks report on every PR (a required check never
# waits for a workflow that was skipped); only the building is left out
# when a PR changes nothing but documentation.
#
#   .github/code-changed.sh <base commit> <pattern>...
#
# Patterns are shell `case` patterns, where * also matches /. Without a base
# to compare with (a tag, a new branch, a run by hand) everything counts.
# Only the two commits' trees are needed, so a shallow checkout is enough.
set -eu
base=${1:-}
[ $# -gt 0 ] && shift
if [ -z "$base" ] || [ "$base" = 0000000000000000000000000000000000000000 ]; then
    echo "No base commit: everything counts as changed." >&2
    echo code=true
    exit 0
fi
if ! git cat-file -e "$base^{commit}" 2>/dev/null &&
    ! git fetch --quiet --no-tags --depth=1 origin "$base"; then
    echo "Base $base not found: everything counts as changed." >&2
    echo code=true
    exit 0
fi
# Listed first, on its own, so that set -e stops on a failed diff (sh has
# no pipefail); names with non-ASCII letters stay as they are.
files=$(git -c core.quotepath=false diff --name-only "$base" HEAD)
changed=$(printf '%s\n' "$files" | while IFS= read -r path; do
    [ -n "$path" ] || continue
    ignored=false
    for pattern in "$@"; do
        # shellcheck disable=SC2254 # the pattern is meant to match
        case $path in $pattern) ignored=true && break ;; esac
    done
    [ "$ignored" = true ] || echo "$path"
done)
if [ -n "$changed" ]; then
    echo "Changed files that need the build:" >&2
    echo "$changed" | sed 's/^/  /' >&2
    echo code=true
else
    echo "Only $* changed: nothing to build." >&2
    echo code=false
fi
