#!/usr/bin/env bash
# ble.c's ms_since where long is 32 bits, as on the Echo: what was 25 days ago was not just now.  The functions' own
# text in a 32-bit program without a C library (nothing of it is needed), run by the PC's own processor.
set -eu
cd "$(dirname "$0")/../.."
[ "$(uname -m)" = x86_64 ] || { echo "ble_since: skipped: needs an x86_64 PC"; exit 0; }
mkdir -p build
{
cat <<'C'
struct timespec { long tv_sec, tv_nsec; };                 /* 32 bits each, as the Echo's */
#define CLOCK_MONOTONIC 1
static long clock_s;
static int clock_gettime(int c, struct timespec *t) { (void)c; t->tv_sec = clock_s; t->tv_nsec = 0; return 0; }
C
grep -E '^static (void now|long long mono_ms)\(' src/hassmic/ble.c
sed -n '/^static long.* ms_since(/,/^}/p' src/hassmic/ble.c
cat <<'C'
void _start(void)
{
    struct timespec then = { 100, 0 };
    clock_s = 100 + 25 * 86400;                            /* more than 2^31 ms later */
    int wrong = ms_since(&then) != 25LL * 86400 * 1000;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(wrong));  /* exit */
    for (;;) { }
}
C
} > build/ble_since_test.c
cc -m32 -ffreestanding -nostdlib -static -fno-pie -no-pie -fno-stack-protector -O2 -Wall -Wno-unused-function \
    build/ble_since_test.c -o build/ble_since_test
build/ble_since_test || { echo "ble_since: FAILED: 25 days later, ms_since does not say 25 days where long is 32 bits"; exit 1; }
echo "ble_since: ok"
