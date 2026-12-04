#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 hidetzu
#
# Checks with llvm-readelf and llvm-nm that a kernel ELF is in a form the loader can load.
#
#   sh check-elf.sh <ELF> <base address>
#
# What is checked (sections 1.1 and 1.2 of ../../SPEC.md, and stricter in places):
#   - ELF64, little endian, x86-64, ET_EXEC
#   - e_entry is the address of _start and equals <base address> (". = " in kernel.ld)
#   - no PT_INTERP and no PT_DYNAMIC (dynamic linking is not handled)
#   - at least one PT_LOAD, and for each: p_vaddr == p_paddr, p_align is 4 KiB,
#     p_vaddr and p_offset are 4 KiB aligned, p_filesz <= p_memsz
#   - the first PT_LOAD starts at <base address>
#   - no undefined symbols (the compiler has not emitted calls to memset and the like)
# On success prints one line and exits 0; otherwise prints the reason and exits 1
set -u

if [ $# -ne 2 ]; then
  echo "usage: $0 <ELF> <base>" >&2
  exit 2
fi
elf=$1
base=$(printf '%d' "$2")
READELF=${READELF:-llvm-readelf}
NM=${NM:-llvm-nm}

fail() {
  echo "check-elf: $elf: $*" >&2
  exit 1
}

hdr=$($READELF -h "$elf") || fail "llvm-readelf -h failed"
field() { echo "$hdr" | sed -n "s/^ *$1: *//p"; }

[ "$(field Class)" = "ELF64" ] || fail "Class is not ELF64: $(field Class)"
case "$(field Data)" in *"little endian"*) ;; *) fail "not little endian" ;; esac
[ "$(field Machine)" = "Advanced Micro Devices X86-64" ] || fail "Machine is not x86-64: $(field Machine)"
case "$(field Type)" in EXEC*) ;; *) fail "Type is not EXEC: $(field Type)" ;; esac

entry=$(printf '%d' "$(field 'Entry point address')")
start=$($NM "$elf" | awk '$3 == "_start" { print "0x" $1 }')
[ -n "$start" ] || fail "no _start symbol"
[ "$entry" -eq "$(printf '%d' "$start")" ] || fail "e_entry ($(field 'Entry point address')) is not _start ($start)"
[ "$entry" -eq "$base" ] || fail "e_entry ($(field 'Entry point address')) is not the base ($2)"

undef=$($NM -u "$elf")
[ -z "$undef" ] || fail "undefined symbols: $undef"

# Columns: Type Offset VirtAddr PhysAddr FileSiz MemSiz Flg Align (Flg may contain spaces, as in "R E")
phdrs=$($READELF -lW "$elf") || fail "llvm-readelf -l failed"
echo "$phdrs" | grep -qE '^ *(INTERP|DYNAMIC) ' && fail "has PT_INTERP or PT_DYNAMIC"

result=$(echo "$phdrs" | awk -v base="$base" '
  # Convert a "0x..." hex string to a number (strtonum exists only in gawk, so it is not used)
  function num(s,   i, v) {
    s = tolower(s); sub(/^0x/, "", s); v = 0
    for (i = 1; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
    return v
  }
  $1 == "LOAD" {
    n++
    off = num($2); va = num($3); pa = num($4); fsz = num($5); msz = num($6); al = num($NF)
    if (va != pa)          { print "PT_LOAD " n ": p_vaddr " $3 " != p_paddr " $4; bad = 1; exit }
    if (al != 4096)        { print "PT_LOAD " n ": p_align " $NF " is not 0x1000"; bad = 1; exit }
    if (va % 4096 != 0)    { print "PT_LOAD " n ": p_vaddr " $3 " is not 4 KiB aligned"; bad = 1; exit }
    if (off % 4096 != 0)   { print "PT_LOAD " n ": p_offset " $2 " is not 4 KiB aligned"; bad = 1; exit }
    if (fsz > msz)         { print "PT_LOAD " n ": p_filesz > p_memsz"; bad = 1; exit }
    if (n == 1 && va != base) { print "PT_LOAD 1 starts at " $3 ", not at the base"; bad = 1; exit }
  }
  END { if (bad) exit; if (n == 0) print "no PT_LOAD"; else print "ok " n }
')
case "$result" in
  ok*) ;;
  *) fail "$result" ;;
esac

echo "check-elf: $elf: ok (ET_EXEC, entry $(field 'Entry point address') = _start, ${result#ok } PT_LOAD, 4 KiB aligned)"
