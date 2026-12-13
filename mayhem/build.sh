#!/usr/bin/env bash
#
# mayhem/build.sh — host build of hekate's parsers for fuzzing.
#
# hekate is a bare-metal ARMv4T payload built with devkitARM; there is no host
# build and no test suite upstream. This script compiles the bdk/bootloader
# translation units that parse untrusted data (Joy-Con UART packets, ini
# configs, patches.ini, BLZ-compressed KIP sections, the SD card's FAT/exFAT
# filesystem) for the host, against a
# small fake board (mayhem/harnesses/hk_host.c: clock, GPIO, heap; hk_file.c:
# FatFs file reads served from the input). The upstream sources are compiled
# unmodified, with $SANITIZER_FLAGS, into every harness.
#
# Outputs (mayhem/out/, gitignored): fuzz_<name> (libFuzzer), fuzz_<name>-standalone,
# and hekate_selftest (normal flags), which mayhem/test.sh runs.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
H=mayhem/harnesses
OUT="$SRC/mayhem/out"
mkdir -p "$OUT"

# Include order matters: the shim dir shadows bdk/mem/heap.h (libc-backed heap).
INC=(-I"$H/shim" -I"$H" -Ibdk -Ibootloader
     '-DGFX_INC="../bootloader/gfx/gfx.h"' '-DFFCFG_INC="../bootloader/libs/fatfs/ffconf.h"'
     -DBL_MAGIC=0x43544349 -DIPL_LOAD_ADDR=0x40008000)
WARN=(-Wno-macro-redefined -Wno-incompatible-library-redeclaration -Wno-builtin-requires-header)
# util.c also holds SoC helpers; keep only what the parsers call.
LINK=(-ffunction-sections -fdata-sections -Wl,--gc-sections)

HOST=("$H/hk_host.c" bdk/utils/util.c)
# The config parsers read their file through a fake f_open/f_gets (hk_file.c);
# the FatFs target links the real FatFs instead, over a RAM disk.
FAKEFS="$H/hk_file.c"

# name -> upstream sources it links (besides the harness and HOST).
declare -A SRCS=(
  [joycon]=""                      # harness #includes bdk/input/joycon.c (resets its statics per input)
  [ini]="bdk/utils/ini.c"
  [kippatch]="bootloader/hos/pkg2_ini_kippatch.c"
  [blz]="bdk/libs/compr/blz.c"
  [fatfs]="bdk/libs/fatfs/ff.c bdk/libs/fatfs/ffunicode.c bdk/libs/fatfs/ffsystem.c"
)

# UBSan relaxations (ASan and every other UBSan check stay on and halting):
#  - null: bdk's list macros (utils/list.h LIST_FOREACH_ENTRY -> types.h
#    CONTAINER_OF/OFFSET_OF) compute member offsets through ((t *)NULL)->m and
#    run on every list walk, so ini/kippatch would abort on any input. A real
#    NULL dereference is still a SEGV that ASan reports.
#  - alignment (blz only): blz_get_footer() forms a `const blz_footer *` at
#    data + size - 12 and reads it with memcpy, deliberately (ARMv4 has no
#    unaligned loads); KIP section sizes need not be multiples of 4.
declare -A RELAX=(
  [ini]="-fno-sanitize=null"
  [kippatch]="-fno-sanitize=null"
  [blz]="-fno-sanitize=alignment"
)

build_one() {
  local name="$1" flags="$2" main="$3" out="$4"
  [ -z "$flags" ] || flags="$flags ${RELAX[$name]:-}"
  # shellcheck disable=SC2086
  $CC $flags "${INC[@]}" "${WARN[@]}" "${LINK[@]}" $main \
      "$H/fuzz_$name.c" ${SRCS[$name]} "${HOST[@]}" \
      $([ "$name" = fatfs ] || echo "$FAKEFS") mayhem/lsan_off.c -o "$out"
}

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$H/standalone_main.o"
for name in "${!SRCS[@]}"; do
  build_one "$name" "$SANITIZER_FLAGS $DEBUG_FLAGS" "$LIB_FUZZING_ENGINE" "$OUT/fuzz_$name"
  build_one "$name" "$SANITIZER_FLAGS $DEBUG_FLAGS" "$H/standalone_main.o" "$OUT/fuzz_$name-standalone"
done
rm -f "$H/standalone_main.o"

# Known-answer self test over the same parsers, NORMAL flags (no sanitizers).
# shellcheck disable=SC2086
$CC -O1 $COVERAGE_FLAGS "${INC[@]}" "${WARN[@]}" "${LINK[@]}" \
    mayhem/selftest/hekate_selftest.c bdk/utils/ini.c bootloader/hos/pkg2_ini_kippatch.c \
    bdk/libs/compr/blz.c bdk/libs/compr/lz4.c "${HOST[@]}" "$FAKEFS" -o "$OUT/hekate_selftest"
