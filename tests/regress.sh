#!/usr/bin/env bash
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
UNTAG=./build/untag

TMP=$(mktemp -d "${TMPDIR:-/tmp}/untag-test.XXXXXX")
PIDS=()

cleanup() {
    if [ "${#PIDS[@]}" -gt 0 ]; then
        for p in "${PIDS[@]}"; do
            kill "$p" 2>/dev/null || true
        done
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT INT TERM

fail() {
    printf 'FAIL: %s\n' "$*" >&2
    exit 1
}

have() {
    printf '%s\n' "$1" | grep -qF -- "$2" || fail "$3 (missing: $2)"
}

hits_n() {
    local out=$1 n=$2 want=$3 label=$4 got
    got=$(printf '%s\n' "$out" | awk -v n="$n" '/^> hits:/ { c++; if (c == n) { print; exit } }')
    [ "$got" = "> hits: $want" ] || fail "$label (expected hits $want, got '${got:-none}')"
}

run() {
    local pid=$1
    shift
    printf '%s\n' "$@" | "$UNTAG" "$pid" 2>&1
}

nap() {
    sleep 0.02 2>/dev/null || sleep 1
}

if [ -z "${CC:-}" ]; then
    if command -v clang >/dev/null 2>&1; then
        CC=clang
    else
        CC=cc
    fi
fi

make -s
"$CC" -O0 -Wall -Wextra tests/target.c -o "$TMP/target"

start_target() {
    local out="$TMP/target.$$.$RANDOM.out"
    "$TMP/target" >"$out" 2>&1 &
    PIDS+=("$!")
    local i=0
    while [ ! -s "$out" ]; do
        i=$((i + 1))
        [ "$i" -lt 500 ] || fail "target did not start"
        nap
    done
    read -r TPID GOLD PRICE _DBL <"$out"
}

printf 'search and write... '
start_target
GOLD_NEXT=$((GOLD + 4))
PRICE_NEXT=$((PRICE + 4))
SPARE_HEX=$((PRICE + 32))
SPARE_F64=$((PRICE + 40))

out=$(run "$TPID" \
    "f i32 1234567" \
    "p i32 $GOLD_NEXT 888" \
    "p i32 $PRICE_NEXT 555" \
    "p f32 $PRICE 2.5" \
    "d $PRICE" \
    "f f32 2.5" \
    "w f32 3.5" \
    "f f32 3.5" \
    "w 4.5" \
    "f f32 4.5" \
    "d $PRICE" \
    "w f64 5.5" \
    "d $PRICE" \
    "p $SPARE_HEX 0x1e5" \
    "p $SPARE_F64 1e3" \
    "q")

hits_n "$out" 1 1 "i32 exact search"
have "$out" "<- i32 888  (4/4)" "i32 write"
have "$out" "<- f32 2.5  (4/4)" "f32 write"
have "$out" "i=[1075838976,555]" "f32 write kept next i32"
hits_n "$out" 2 1 "f32 refilter"
have "$out" "wrote 1/1" "w f32"
hits_n "$out" 3 1 "f32 after w f32"
hits_n "$out" 4 1 "f32 after default w"
have "$out" "i=[1083179008,555]" "default w used f32"
have "$out" "d=5.5" "w f64"
have "$out" "<- i32 485  (4/4)" "auto hex used i32"
have "$out" "<- f64 1000  (8/8)" "auto decimal used f64"
kill "$TPID" 2>/dev/null || true
echo ok

printf 'snapshot... '
start_target
SNAP="$TMP/snap"
out=$(run "$TPID" \
    "s $SNAP" \
    "p f32 $PRICE 2.5" \
    "+ f32" \
    "p f32 $PRICE 1.0" \
    "- f32" \
    "p f32 $PRICE 1.0" \
    "+ f32" \
    "q")

have "$out" "snapshot ready: $SNAP" "snapshot saved"
hits_n "$out" 1 1 "snapshot inc"
hits_n "$out" 2 1 "snapshot dec"
hits_n "$out" 3 0 "snapshot no increase"
kill "$TPID" 2>/dev/null || true
echo ok

printf 'hits cap... '
start_target
out=$(printf 'f i32 0\nq\n' | "$UNTAG" --max-hits 10 "$TPID" 2>&1)
have "$out" "too many hits (limit 10)" "exact search cap"

out=$(printf 'f i32 1234567\nq\n' | "$UNTAG" --max-hits 1 "$TPID" 2>&1)
have "$out" "hits: 1" "hit limit boundary"

CAP_SNAP="$TMP/cap.snap"
out=$(printf 's %s\nu\nq\n' "$CAP_SNAP" | "$UNTAG" --max-hits=10 "$TPID" 2>&1)
have "$out" "too many hits (limit 10)" "snapshot cap"
rm -f "$CAP_SNAP"

kill "$TPID" 2>/dev/null || true
echo ok

if command -v bash >/dev/null 2>&1; then
    printf 'package discovery... '
    PKG="com.untag.test.$$"
    cp "$TMP/target" "$TMP/libtest.so"
    out1="$TMP/pkg1.out"
    out2="$TMP/pkg2.out"

    bash -c 'exec -a "$0" "$@"' "$PKG" "$TMP/target" >"$out1" 2>&1 &
    PIDS+=("$!")
    bash -c 'exec -a "$0" "$@"' "$PKG" "$TMP/target" "$TMP/libtest.so" >"$out2" 2>&1 &
    PIDS+=("$!")

    i=0
    while [ ! -s "$out1" ] || [ ! -s "$out2" ]; do
        i=$((i + 1))
        [ "$i" -lt 500 ] || fail "package targets did not start"
        nap
    done

    read -r _P1 _ _ _ <"$out1"
    read -r P2 _ _ _ <"$out2"

    out=$(printf 'q\n' | "$UNTAG" --lib libtest.so "$PKG" 2>&1)
    have "$out" "package $PKG -> pid $P2" "--lib selection"

    out=$(printf 'q\n' | "$UNTAG" "$PKG" 2>&1)
    have "$out" "warning: 2 processes match $PKG" "multiple match warning"

    kill "$_P1" "$P2" 2>/dev/null || true
    echo ok
else
    echo "package discovery... skipped (bash not found)"
fi

echo "all regression tests passed"
