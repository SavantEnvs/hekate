#!/usr/bin/env bash
#
# mayhem/test.sh — run hekate's known-answer self test (mayhem/selftest/,
# built by mayhem/build.sh with normal flags). hekate ships no test suite of
# its own; the self test asserts decoded values for the parsers the fuzz
# targets reach: the Joy-Con/Sio UART driver (joycon_poll), the ini parser,
# the patches.ini KIP patch parser, and the BLZ and LZ4 decompressors.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# Every check the self test must report (a missing line counts as a failure).
EXPECTED=(
  joycon_sio_connect joycon_sio_buttons joycon_sio_sticks
  joycon_sio_short_report_ignored joycon_sio_bad_crc_ignored
  ini_parse_ok ini_sections ini_config_kvs ini_special_l4t ini_special_payload
  kippatch_parse_ok kippatch_hash kippatch_patch0 kippatch_patch1
  lz4_literals lz4_match lz4_bound
  blz_footer blz_decompress
)

runner="$SRC/mayhem/out/hekate_selftest"
if [ ! -x "$runner" ]; then
  echo "missing $runner — run mayhem/build.sh first" >&2
  emit_ctrf "hekate-selftest" 0 "${#EXPECTED[@]}"
  exit 1
fi

out="$("$runner" 2>&1)"; rc=$?
echo "$out"
passed=0; failed=0
for t in "${EXPECTED[@]}"; do
  if grep -qx "PASS $t" <<<"$out"; then passed=$((passed + 1)); else echo "FAILED: $t"; failed=$((failed + 1)); fi
done
if [ "$rc" -ne 0 ] && [ "$failed" -eq 0 ]; then
  echo "self test exited $rc"; failed=1
fi
emit_ctrf "hekate-selftest" "$passed" "$failed"
