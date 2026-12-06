/* Bit-exact Espresso fres / frsqrte estimates.
 *
 * Lookup tables and algorithm from Cemu (src/Cafe/HW/Espresso/Interpreter/PPCInterpreterFPU.cpp),
 * Copyright (c) Cemu contributors, licensed under the Mozilla Public License 2.0.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ppc.h"

const PpcEstEntry ppc_frsqrte_table[32] = {
    {0x1a7e800, 0x568}, {0x17cb800, 0x4f3}, {0x1552800, 0x48d}, {0x130c000, 0x435},
    {0x10f2000, 0x3e7}, {0xeff000, 0x3a2},  {0xd2e000, 0x365},  {0xb7c000, 0x32e},
    {0x9e5000, 0x2fc},  {0x867000, 0x2d0},  {0x6ff000, 0x2a8},  {0x5ab800, 0x283},
    {0x46a000, 0x261},  {0x339800, 0x243},  {0x218800, 0x226},  {0x105800, 0x20b},
    {0x3ffa000, 0x7a4}, {0x3c29000, 0x700}, {0x38aa000, 0x670}, {0x3572000, 0x5f2},
    {0x3279000, 0x584}, {0x2fb7000, 0x524}, {0x2d26000, 0x4cc}, {0x2ac0000, 0x47e},
    {0x2881000, 0x43a}, {0x2665000, 0x3fa}, {0x2468000, 0x3c2}, {0x2287000, 0x38e},
    {0x20c1000, 0x35e}, {0x1f12000, 0x332}, {0x1d79000, 0x30a}, {0x1bf4000, 0x2e6},
};

const PpcEstEntry ppc_fres_table[32] = {
    {0x7ff800, 0x3e1}, {0x783800, 0x3a7}, {0x70ea00, 0x371}, {0x6a0800, 0x340},
    {0x638800, 0x313}, {0x5d6200, 0x2ea}, {0x579000, 0x2c4}, {0x520800, 0x2a0},
    {0x4cc800, 0x27f}, {0x47ca00, 0x261}, {0x430800, 0x245}, {0x3e8000, 0x22a},
    {0x3a2c00, 0x212}, {0x360800, 0x1fb}, {0x321400, 0x1e5}, {0x2e4a00, 0x1d1},
    {0x2aa800, 0x1be}, {0x272c00, 0x1ac}, {0x23d600, 0x19b}, {0x209e00, 0x18b},
    {0x1d8800, 0x17c}, {0x1a9000, 0x16e}, {0x17ae00, 0x15b}, {0x14f800, 0x15b},
    {0x124400, 0x143}, {0xfbe00, 0x143},  {0xd3800, 0x12d},  {0xade00, 0x12d},
    {0x88400, 0x11a},  {0x65000, 0x11a},  {0x41c00, 0x108},  {0x20c00, 0x106},
};

double ppc_frsqrte(double input) { return ppc_frsqrte_inl(input); }
double ppc_fres(double input) { return ppc_fres_inl(input); }

/* (this fork, campaign G) WWHD_FAST_PSQ (see ppc.h psq_load_l): the switch, and mode 2's check (the old slow path
 * does the work; the inline fast-cast one is compared with it). On by default on the Switch since 2026-12-06
 * (WWHD_FAST_PSQ=0 under [dev]: off); unset elsewhere: off. */
#ifdef __SWITCH__
#define WWHD_FAST_DEFAULT 1 /* (2026-12-06) on by default on the Switch; 0 under [dev] turns it off */
#else
#define WWHD_FAST_DEFAULT 0
#endif
int wwhd_fast_psq = 0;
__attribute__((constructor)) static void wwhd_fast_psq_env(void) {
    const char* e = getenv("WWHD_FAST_PSQ");
    wwhd_fast_psq = e ? atoi(e) : WWHD_FAST_DEFAULT;
}
unsigned long long wwhd_fast_psq_n[2], wwhd_fast_psq_bad[2];  /* [0] loads, [1] stores (halves compared) */
void wwhd_psq_load_check(Cpu* c, double* p0, double* p1, uint32_t ea, int w, int i) {
    double a0, a1, b0, b1;
    psq_load_slow_l(c, &a0, &a1, ea, w, i);
    psq_fc_load_l(&b0, &b1, ea, w, i + 2);
    __atomic_fetch_add(&wwhd_fast_psq_n[0], 2, __ATOMIC_RELAXED);
    if (f64_as_u64(a0) != f64_as_u64(b0)) __atomic_fetch_add(&wwhd_fast_psq_bad[0], 1, __ATOMIC_RELAXED);
    if (f64_as_u64(a1) != f64_as_u64(b1)) __atomic_fetch_add(&wwhd_fast_psq_bad[0], 1, __ATOMIC_RELAXED);
    *p0 = a0;
    *p1 = a1;
}
void wwhd_psq_store_check(Cpu* c, double v0, double v1, uint32_t ea, int w, int i) {
    const int t = i + 2, sz = (t == 4 || t == 6) ? 1 : 2;
    const uint32_t d0 = psq_fc_quant(v0, t), d1 = psq_fc_quant(v1, t);
    psq_store_slow_l(c, v0, v1, ea, w, i);
    __atomic_fetch_add(&wwhd_fast_psq_n[1], w ? 1 : 2, __ATOMIC_RELAXED);
    if ((sz == 1 ? ld8(ea) : ld16(ea)) != d0) __atomic_fetch_add(&wwhd_fast_psq_bad[1], 1, __ATOMIC_RELAXED);
    if (!w && (sz == 1 ? ld8(ea + 1) : ld16(ea + 2)) != d1) __atomic_fetch_add(&wwhd_fast_psq_bad[1], 1, __ATOMIC_RELAXED);
}
