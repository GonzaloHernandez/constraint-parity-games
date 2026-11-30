#!/bin/sh
# Bundles the Chuffed engine into one relocatable object whose only public
# symbol is ChuffedSolver::solve.
#
# Chuffed and Sonar define the same global names (Engine::propagate, Lit,
# Clause, ...), so linking both into noc would clash or, for inline
# functions, silently merge them. The object and the Chuffed archives are
# partially linked (ld -r) and every symbol they define, except
# ChuffedSolver::*, is renamed with a chf_ prefix. Undefined symbols (libstdc++,
# Game, TarjanSCC) still resolve against the rest of noc.
#
# Usage: bundle-chuffed.sh <ld> <nm> <objcopy> <out.o> <objects...> -- <archives...>
set -e
LD=$1; NM=$2; OBJCOPY=$3; OUT=$4; shift 4

OBJS=""
while [ "$1" != "--" ]; do OBJS="$OBJS $1"; shift; done
shift

# Archives twice: libchuffed and libchuffed_fzn depend on each other.
# --force-group-allocation dissolves the COMDAT groups: objcopy renames
# symbols but not group signatures, so the final link would otherwise keep
# Sonar's group of a shared name (e.g. vec<int>::~vec) and discard
# Chuffed's, leaving the renamed chf_ symbol pointing at nothing.
"$LD" -r --force-group-allocation -o "$OUT.raw" $OBJS "$@" "$@"
"$NM" --defined-only -g --format=posix "$OUT.raw" |
    awk '{print $1}' | grep -v '^_ZN13ChuffedSolver' | sort -u |
    awk '{print $1" chf_"$1}' > "$OUT.syms"
"$OBJCOPY" --redefine-syms="$OUT.syms" "$OUT.raw" "$OUT"
rm -f "$OUT.raw" "$OUT.syms"
