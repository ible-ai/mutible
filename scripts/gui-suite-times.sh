#!/bin/bash
# gui-suite-times.sh LOG... — the table of each Mac GUI suite's time on CI
# (mac/tests/gui/suite-times.txt), from the logs of a CI run's macOS job,
# which CI's GUI checks split into processes by (tests/GuiSplit.h).
#
# A LOG is the job's whole log (`gh run view <run> --job <job> --log`) or
# the GUI checks' own logs (the mac-gui-checks artifact's ci-logs), read
# for the line the harness ends each suite with, "<suite>: N passed, M
# failed (S s)". A retry's lines are left out, and a suite that failed
# counts for nothing (a failure's wait to its limit is not its time).
# Where a suite is in several logs, its longest time wins; a suite the
# table had and these logs lack keeps its old time when the old table is
# given with --keep FILE. The table goes to stdout:
#
#   gh run view 50947026847 --job 157276911818 --log >/tmp/mac.log
#   scripts/gui-suite-times.sh --keep mac/tests/gui/suite-times.txt /tmp/mac.log \
#       >/tmp/t && mv /tmp/t mac/tests/gui/suite-times.txt
set -euo pipefail
keep=
if [ "${1:-}" = --keep ]; then
    keep="$2"
    shift 2
fi
[ $# -ge 1 ] || {
    echo "usage: gui-suite-times.sh [--keep OLD-TABLE] LOG..." >&2
    exit 2
}
{
    echo "# Each Mac GUI suite's seconds on CI's macOS runner, which CI splits the"
    echo "# GUI checks into processes by (tests/GuiSplit.h, .github/workflows/ci.yml)."
    echo "# Made by scripts/gui-suite-times.sh from a CI run's log; a suite not here"
    echo "# is counted at the median until the table is made again."
    {
        cat "$@" | tr -d '\r' | grep -v 'retry|' |
            sed -nE 's/^.*[] ]([a-z][a-z0-9_]*):[0-9]+ passed, 0 failed \(([0-9.]+) s\)$/\1 \2 new/p; s/^([a-z][a-z0-9_]*): [0-9]+ passed, 0 failed \(([0-9.]+) s\)$/\1 \2 new/p'
        if [ -n "$keep" ]; then
            sed -e 's/#.*//' "$keep" | awk 'NF == 2 { print $1, $2, "old" }'
        fi
    } | awk '
        $3 == "new" { if (!($1 in t) || $2 > t[$1]) t[$1] = $2; fresh[$1] = 1; next }
        !($1 in fresh) { t[$1] = $2 }
        END { for (s in t) printf "%s %.1f\n", s, t[s] }' | sort
}
