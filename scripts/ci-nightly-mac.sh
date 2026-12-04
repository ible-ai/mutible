#!/bin/bash
# ci-nightly-mac.sh — the checks GitHub's CI used to gate merges with, run on
# this Mac overnight instead (since 2026-12-01: GitHub stopped running the
# account's Actions, and main no longer requires "CI passed"; docs/ci.md).
#
# launchd tries it every half hour from midnight to 05:30
# (scripts/ci-nightly-install-mac.sh). It runs
# scripts/ci-local.sh in full (the core tests with clang and g++, ASan,
# UBSan and TSan, the app, check-minos, the LaTeX sweep, the GUI checks and
# the release zip) on origin/main, then on the head of each open pull
# request, each in a worktree of its own under $STATE, never the checkout
# you work in. A tree that has passed before is not run again.
#
#   scripts/ci-nightly-mac.sh          as launchd runs it: only between
#                                      00:00 and 05:59, and only when the
#                                      keyboard and mouse have been idle 10
#                                      minutes (the GUI checks take the
#                                      keyboard)
#   scripts/ci-nightly-mac.sh --now    now, whatever the hour or idle time
#   --quick                            ci-local.sh --quick instead (no GUI,
#                                      no sanitizers): to try the plumbing
#   --main-only                        not the pull requests
#
# Until 2026-12-02 launchd tried once, at midnight, and a Mac used at
# 00:15 missed the night.
#
# A Mac on battery is not run (caffeinate cannot keep it awake: it sleeps
# with its lid shut and wakes for a few seconds at a time), and a run the
# Mac slept through is not a failure: on 2026-12-04 main's run crept for
# 530 minutes in maintenance wakes, and every wait that crossed a sleep
# timed out (term:credit, hostgit:sync, sessionweb, zoomfit, ...). Such a
# run is "slept" in the summary, its status "error", and the next try runs
# it again.
#
# What it leaves, under $STATE (~/.cache/mutible-nightly):
#   failed       one line per tree that failed: tree night commit ref
#                (not run again the same night)
#   passed       one line per tree that passed: tree commit ref date
#                (scripts/release.sh skips its GUI checks for a tree here;
#                a merge commit of an up-to-date branch has its tree)
#   runs/<date>-<ref>/   ci-local.sh's logs; summary.txt the last night's
#   nightly.log  this script's own lines, every night
# Each result is also posted on its commit as the status "local CI (Mac)",
# so a pull request shows it (not for --quick), and a notification says how
# the night went.
set -u
# The checkout whose .git it uses: MUTIBLE_REPO when launchd runs a copy of
# this script (ci-nightly-install-mac.sh), else the one it is in.
REPO="${MUTIBLE_REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
STATE="${MUTIBLE_NIGHTLY_DIR:-$HOME/.cache/mutible-nightly}"
APP_REPO="${MUTIBLE_APP_REPO:-ible-ai/mutible}"
now=0 quick=0 prs=1
for a in "$@"; do
    case "$a" in
    --now) now=1 ;;
    --quick) quick=1 ;;
    --main-only) prs=0 ;;
    -h|--help) sed -n '2,32p' "$0"; exit 0 ;;
    *) echo "ci-nightly-mac.sh: unknown option $a (see --help)" >&2; exit 2 ;;
    esac
done
mkdir -p "$STATE/runs"
exec >>"$STATE/nightly.log" 2>&1
log() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*"; }

idle_seconds() {
    ioreg -c IOHIDSystem | awk '/HIDIdleTime/ {print int($NF/1000000000); exit}'
}
hour=$((10#$(date +%H)))
if [ "$now" = 0 ]; then
    # A Mac asleep at midnight runs a missed launchd job when it wakes:
    # that is morning, someone is at it, and it is skipped.
    if [ "$hour" -ge 6 ]; then log "skipped: $(date +%H:%M) is not night"; exit 0; fi
    idle="$(idle_seconds)"
    if [ "${idle:-0}" -lt 600 ]; then log "skipped: in use (idle ${idle:-?} s)"; exit 0; fi
    if pmset -g ps | head -1 | grep -q "Battery Power"; then log "skipped: on battery"; exit 0; fi
fi

# When the Mac last went to sleep, in seconds since 1970 (0 if unknown).
slept_at() {
    sysctl -n kern.sleeptime 2>/dev/null | sed -n 's/.*sec = \([0-9]*\),.*/\1/p' | grep . || echo 0
}

# One at a time.
lock="$STATE/lock"
if ! mkdir "$lock" 2>/dev/null; then
    if kill -0 "$(cat "$lock/pid" 2>/dev/null)" 2>/dev/null; then log "skipped: a run is going"; exit 0; fi
    rm -rf "$lock"; mkdir "$lock"
fi
echo $$ >"$lock/pid"
trap 'rm -rf "$lock"' EXIT

cd "$REPO" || exit 2
log "start ($([ "$quick" = 1 ] && echo quick || echo full))"
git fetch --quiet origin '+refs/heads/*:refs/remotes/origin/*' || { log "git fetch failed"; exit 1; }

# What to run: main, then each open pull request's head, oldest first.
# The list comes from REST's pulls, not gh pr list: while GitHub has the
# account flagged (since 2026-11-28), GraphQL's pullRequests and search
# count no open pull request at all, and the REST list still has every
# one, so with gh pr list the nights of 2026-12-01 and 12-02 ran no pull
# request.
targets=("main $(git rev-parse origin/main)")
if [ "$prs" = 1 ]; then
    while read -r num sha; do
        [ -n "$num" ] || continue
        git fetch --quiet origin "pull/$num/head" 2>/dev/null || continue
        targets+=("pr$num $sha")
    done < <(gh api "repos/$APP_REPO/pulls?state=open&per_page=30" \
                 --jq 'sort_by(.number)[] | "\(.number) \(.head.sha)"' 2>/dev/null)
    log "open pull requests: $(( ${#targets[@]} - 1 ))"
fi

status() {   # status SHA STATE DESCRIPTION: the commit's "local CI (Mac)" status on GitHub
    [ "$quick" = 1 ] && return   # a quick run proves nothing about the commit
    gh api --silent -X POST "repos/$APP_REPO/statuses/$1" -f state="$2" \
        -f context="local CI (Mac)" -f description="$3" >/dev/null 2>&1 ||
        log "  (could not post the status on GitHub)"
}

tree="$STATE/tree"
# The night's summary is written aside, and replaces the last one only when
# a tree ran: a later try that finds nothing new keeps it.
summary="$STATE/runs/summary.next"
: >"$summary"
night="$(date +%Y-%m-%d)"
passed=0 failed=0 interrupted=0
for t in "${targets[@]}"; do
    ref="${t%% *}" sha="${t#* }"
    treesha="$(git rev-parse "$sha^{tree}" 2>/dev/null)" || { log "$ref: no commit $sha"; continue; }
    if [ "$quick" = 0 ] && grep -q "^$treesha " "$STATE/passed" 2>/dev/null; then
        log "$ref ${sha:0:8}: this tree passed before"
        echo "same    $ref ${sha:0:8}" >>"$summary"
        continue
    fi
    # A tree that failed tonight is not run again tonight (--now runs it).
    if [ "$now" = 0 ] && grep -q "^$treesha $night" "$STATE/failed" 2>/dev/null; then
        log "$ref ${sha:0:8}: failed earlier tonight"
        echo "failed  $ref ${sha:0:8}: earlier tonight" >>"$summary"
        continue
    fi
    # No new run starts late in the night: a full one takes about 25 minutes.
    if [ "$now" = 0 ] && [ $((10#$(date +%H) * 60 + 10#$(date +%M))) -ge 330 ]; then
        log "stopped: 05:30, $ref and after left for tomorrow"; break
    fi
    if [ -d "$tree/.git" ] || [ -f "$tree/.git" ]; then
        git -C "$tree" checkout --quiet --force --detach "$sha" && git -C "$tree" clean -qfdx -e build/
    else
        git worktree add --quiet --force --detach "$tree" "$sha"
    fi || { log "$ref: could not check out ${sha:0:8}"; continue; }
    runlogs="$STATE/runs/$(date +%Y%m%d)-$ref"
    rm -rf "$runlogs"
    log "$ref ${sha:0:8}: running"
    status "$sha" pending "running overnight on the Mac"
    if [ "$quick" = 1 ]; then args=(--quick); else args=(--gui); fi
    t0=$SECONDS
    began=$(date +%s)
    # caffeinate: no idle sleep in the middle of a run, and none on power
    # with the lid shut (-s).
    (cd "$tree" && caffeinate -i -s scripts/ci-local.sh "${args[@]}") >"$STATE/runs/last-output.log" 2>&1
    result=$?
    took=$(( (SECONDS - t0) / 60 ))
    slept=0
    [ "$(slept_at)" -ge "$began" ] && slept=1
    mkdir -p "$runlogs"
    cp -R "$tree/build/ci-local/." "$runlogs/" 2>/dev/null
    cp "$STATE/runs/last-output.log" "$runlogs/output.log"
    # The sanitizer and g++ builds are 850 MB of the worktree's 1 GB, on an
    # internal disk with a few GB free: rebuilt each night instead.
    rm -rf "$tree/build/test-asan" "$tree/build/test-tsan" "$tree/build/test-gcc"
    if [ "$result" = 0 ]; then
        passed=$((passed + 1))
        [ "$quick" = 0 ] && echo "$treesha $sha $ref $(date +%Y-%m-%dT%H:%M)" >>"$STATE/passed"
        log "$ref ${sha:0:8}: passed ($took min)"
        echo "passed  $ref ${sha:0:8} ($took min)" >>"$summary"
        status "$sha" success "passed overnight ($took min)"
    elif [ "$slept" = 1 ]; then
        # Not recorded in failed: the next try runs it again.
        log "$ref ${sha:0:8}: the Mac slept during the run ($took min), not counted, logs in $runlogs"
        echo "slept   $ref ${sha:0:8} ($took min): the Mac slept during the run; tried again later" >>"$summary"
        status "$sha" error "interrupted: the Mac slept during the run"
        interrupted=$((interrupted + 1))
    else
        failed=$((failed + 1))
        [ "$quick" = 0 ] && echo "$treesha $night $sha $ref" >>"$STATE/failed"
        log "$ref ${sha:0:8}: FAILED ($took min), logs in $runlogs"
        {
            echo "FAILED  $ref ${sha:0:8} ($took min): $runlogs"
            grep -E '^(FAIL|FATAL|ERROR)|^  FAIL|FAILED ' "$runlogs/output.log" | head -20 | sed 's/^/          /'
        } >>"$summary"
        status "$sha" failure "failed overnight: $runlogs on the Mac"
    fi
done

log "done: $passed passed, $failed failed, $interrupted slept through"
# The half-hourly tries after a night's run find nothing new: no notice.
[ $((passed + failed + interrupted)) = 0 ] && { rm -f "$summary"; exit 0; }
mv "$summary" "$STATE/runs/summary.txt"
summary="$STATE/runs/summary.txt"
msg="$passed passed, $failed failed"
[ "$interrupted" -gt 0 ] && msg="$msg, $interrupted slept through"
[ "$failed" -gt 0 ] && msg="$msg: $STATE/runs/summary.txt"
osascript -e "display notification \"$msg\" with title \"mutible nightly checks\"" >/dev/null 2>&1
[ "$failed" = 0 ]
