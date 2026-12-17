#!/bin/sh
# Stack frame sizes (bytes) of ge_patch_dev.elf's functions, largest first.
# GePatch's hooks run on the calling game thread's kernel stack: a frame-size
# jump in a hook crashed Adrenaline (dev15, STATUS Next 3). Rule (AGENTS.md
# Decisions): every chain from a hook <= 632 bytes (dev9's flip hook, the
# largest that booted; dev15's 696 crashed).
# Usage: tools/stackframes.sh [elf] [count]
ELF=${1:-ge_patch_dev.elf}
N=${2:-15}
OBJDUMP=psp-objdump
command -v $OBJDUMP >/dev/null 2>&1 || OBJDUMP="$HOME/Documents/Personal/shared/toolchain/pspdev/bin/psp-objdump"
"$OBJDUMP" -d "$ELF" | awk '/^[0-9a-f]+ <.*>:$/ {fn=$2} /addiu\tsp,sp,-/ {split($0,a,"-"); if (!(fn in seen)) {seen[fn]=1; print a[length(a)], fn}}' | sort -rn | head -n "$N"
