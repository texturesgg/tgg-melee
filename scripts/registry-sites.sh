#!/usr/bin/env bash
# registry-sites.sh [-l]: the places in game/src/melee the fighter and stage registries
# depend on (tgg-melee-goals/registries-plan.md), counted per file, so a count that moves
# after a change or an upstream decomp merge gets noticed. -l lists every site instead.
#
# - tables sized by a kind count ([Ft_Kind_Max], [ChKind_Max], [CKind_...], [NUM_STAGES])
# - bounds: every other use of Ft_Kind_Max, ChKind_Max and NUM_STAGES
# - literal fighter, character and stage kinds in code (Ft_Kind_*, CKind_*/ChKind_*,
#   Gr_Kind_*, St_Kind_*), outside the enums that define them
# - literal character counts in the character select (0x19 and 25)
set -euo pipefail
cd "$(dirname "$0")/../game/src/melee"
list=0
[ "${1:-}" = -l ] && list=1

# The enums themselves aren't sites
skip='ft/forward\.h|gr/forward\.h|mn/forward\.h|ft/types\.h:[0-9]+: *[A-Za-z]'

count() {
    local name=$1 pattern=$2 where=${3:-.}
    local hits
    hits=$(grep -rnE --include='*.c' --include='*.h' "$pattern" $where | sed 's|^\([^.]\)|./\1|' | grep -vE "^\./($skip)" || true)
    if [ $list = 1 ]; then
        echo "## $name"
        printf '%s\n' "$hits" | sed '/^$/d'
        return
    fi
    local total
    total=$(printf '%s\n' "$hits" | sed '/^$/d' | wc -l)
    echo "## $name: $total"
    printf '%s\n' "$hits" | sed '/^$/d' | cut -d: -f1 | sed 's|^\./||' | sort | uniq -c | sort -rn
}

count "tables sized by a kind count" '\[(Ft_Kind_Max|ChKind_Max|CKind_[A-Za-z]*Count|NUM_STAGES)\]'
count "other uses of the counts" '\b(Ft_Kind_Max|ChKind_Max|NUM_STAGES)\b'
count "literal fighter kinds" '\bFt_Kind_[A-Za-z0-9]+'
count "literal character kinds" '\b(CKind|ChKind)_[A-Za-z0-9]+'
count "literal ground kinds" '\bGr_Kind_[A-Za-z0-9]+'
count "literal stage kinds" '\bSt_Kind_[A-Za-z0-9]+'
count "character select counts (0x19, 25)" '(\b0x19\b|[^0-9.x]25[^0-9.])' mn/mncharsel.c
