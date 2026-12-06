/* (this fork, campaign C) WWHD_FAST_MTX: the switch of the native PSMTXConcat (ppc_mtx.h) and mode 2's check.
 * On by default on the Switch since 2026-12-06 (WWHD_FAST_MTX=0 under [dev]: off); unset elsewhere: off. */
#include <stdlib.h>

#include "ppc.h"
#include "ppc_mtx.h"

#ifdef __SWITCH__
#define WWHD_FAST_DEFAULT 1 /* (2026-12-06) on by default on the Switch; 0 under [dev] turns it off */
#else
#define WWHD_FAST_DEFAULT 0
#endif
int wwhd_fast_mtx = 0;
__attribute__((constructor)) static void wwhd_fast_mtx_env(void) {
    const char* e = getenv("WWHD_FAST_MTX");
    if (PPC_MTX_NATIVE) wwhd_fast_mtx = e ? atoi(e) : WWHD_FAST_DEFAULT;
}
/* per routine (concat): calls checked, calls with a difference, words / register halves that differ */
unsigned long long wwhd_fast_mtx_n[1], wwhd_fast_mtx_bad[1], wwhd_fast_mtx_diff[1];

void wwhd_mtx_check(Cpu* c, int kind, PpcFunc ref, uint32_t fmask, PpcMtxRes* o) {
    const uint32_t r3 = c->r[3], r4 = c->r[4], r5 = c->r[5];
    /* the inputs of the native routine are the original's: c holds the registers at the function's entry */
    const double s14 = c->f[14].ps1, s15 = c->f[15].ps1, s31 = c->f[31].ps1;
    const uint32_t dst = r5, words = 12;
    (void)kind, (void)r4;  /* PPC_MTX_CONCAT, the only one */
    ppc_mtx_concat(r3, r4, r5, 0, o);
    /* (the generated fast path sets these from its own locals) */
    o->f[14][0] = c->f[14].ps0; o->f[14][1] = ppc_mtx_saved_ps1(s14);
    o->f[15][0] = c->f[15].ps0; o->f[15][1] = ppc_mtx_saved_ps1(s15);
    o->f[31][0] = c->f[31].ps0; o->f[31][1] = ppc_mtx_saved_ps1(s31);
    ref(c);  /* the recompiled original: stores and writes back its registers */
    unsigned long long diff = 0;
    for (uint32_t i = 0; i < words; i++)
        if (ld32(dst + 4 * i) != o->out[i]) diff++;
    for (int n = 0; n < 32; n++) {
        if (!(fmask >> n & 1)) continue;
        for (int l = 0; l < 2; l++) {
            const double got = l ? c->f[n].ps1 : c->f[n].ps0;
            if (f64_as_u64(got) != f64_as_u64(o->f[n][l])) diff++;
            o->f[n][l] = got;  /* the game goes on with the original's values */
        }
    }
    __atomic_fetch_add(&wwhd_fast_mtx_n[kind], 1, __ATOMIC_RELAXED);
    if (diff) {
        __atomic_fetch_add(&wwhd_fast_mtx_bad[kind], 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&wwhd_fast_mtx_diff[kind], diff, __ATOMIC_RELAXED);
    }
}
