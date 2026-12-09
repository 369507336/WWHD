// (this fork, 9 Dec 2026) Replayed draws, stage 1 (WWHD_REPLAY_DRAWS=1 / "replaydraws 1"): the model and camera
// patch. Ported from upstream ZeldaWWHDRecomp v0.6.1 runtime/src/cheapib/cheapib_models.h (MIT), without its stage 2
// calls and its verify mode. Included into interp.cpp before the viewCalc hook (it uses interp's model records,
// g_mstats / g_ubo_done, and its camera hook).
//
// A replayed in-between draws nothing: the painter calls the logic pass's display lists again. Those lists bind each
// model's uniform blocks in the ring slot its viewCalc (ModelPipeline_l::advanceFrame, 027F55FC) selected on the logic
// pass. Here, on a replayed pass, every viewCalc of the logic pass is run again into that same slot:
// - the logic pass notes each call (model, the slot index before its flip, its joint matrices as they were, the
//   uniform pairs it advances, the projection in effect);
// - first the camera process the logic pass drew is drawn again by interp's camera hook (hook_024FFC40), blended at
//   this pass's fraction (exact on the record pass), so j3dSys's view and projection are this pass's;
// - a blended pass re-runs interp's viewCalc hook for the models it blended on the logic pass (all of them when the
//   view moved, which is most of play): the blend at this pass's fraction, then only the two matrix updates (palette
//   027DE778, views 027DE780; the material blocks keep the logic pass's bytes, as no actor Draw ran);
// - then the HD shadow prepass at this pass's camera (replay_draws.cpp shadow_rerun, #745 / #748) and a drain of the
//   update_ubo queue (PipelineFrameQueue::finishFrame 027F9994), so every queued upload lands before the painter.
// Not patched (counted or skipped): particle models, Sploosh Kaboom's pooled markers, models whose joints changed.
#pragma once
#include "replay_draws.h"
#include <array>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" void hook_027F55FC(Cpu* c);
extern "C" void hook_024FFC40(Cpu* c);
extern "C" void f_027F5018_orig(Cpu* c);
namespace interp {
namespace replay_models {

constexpr uint32_t kBufferIndex = 0x6C;  // ModelPipeline_l::mBufferIndex (u8)

struct Call {
    uint32_t model, jnt, mtx, n;
    uint8_t index_before;     // mBufferIndex at the call (advanceFrame flips it first)
    uint8_t marker_cell;      // Sploosh Kaboom marker (not patched when nonzero)
    bool blended = false;     // the logic pass drew it blended
    bool multi = false;       // the model's joints have more than one call this pass
    uint32_t words_at = 0;    // offset into words: the joint matrices at the call
    uint32_t pairs_at = 0, pairs_n = 0;  // offset into pairs: the uniform pairs this call advances
    uint32_t proj = 0;        // index into State::projs: the projection in effect at the call
};
constexpr uint32_t kPages = 0x60, kLightingCount = 0x70, kFinishObject = 0x84, kFinishDisabled = 0x88;
constexpr uint32_t kPageSize = 0x23C, kPairActive = 0x48, kPairPrevious = 0x4C;
constexpr uint32_t kFrameQueuePtr = 0x101F997C, kQueueCompleted = 0x388;
constexpr uint32_t kProjection = 0x104B470C;  // sJ3DProjection (Mtx44)
constexpr uint32_t kView = 0x104B45F8;        // j3dSys's view
using Proj = std::array<uint32_t, 16>;
struct State {
    std::vector<Call> calls;
    std::vector<uint32_t> words;
    std::vector<std::pair<uint32_t, uint32_t>> pairs;  // (pair, mActiveIndex before the call)
    std::vector<Proj> projs;
    Proj proj{};
    uint32_t camera = 0, camera_id = 0;
    uint32_t view[12] = {};
    uint32_t blended_at_note = 0;
    bool open = false;
    bool valid = false;
    uint64_t logic_calls = 0, logic_blended = 0, multi = 0, sploosh = 0, patched = 0, recorded = 0, passes = 0;
    uint64_t cam_drawn = 0, cam_moved = 0, pairs_set = 0, drains = 0, own_proj = 0, changed = 0;
};
inline State g_rm;

inline std::string report();

// The UBO update 027F5018 first runs each material's apply object (colours an actor's draw set up just before it),
// then the three view updates. On a replayed pass no actor draw ran: only the two matrix updates run, the material
// blocks keep the logic pass's bytes, which the logic lists bind.
inline bool g_patching = false;
inline void ubo_update(Cpu* c) {
    if (!g_patching) {
        f_027F5018_orig(c);
        return;
    }
    const uint32_t model = c->r[3];
    guest_call(c, 0x027DE778, {model + 0x14, uint32_t(ld8(model + kBufferIndex))});
    guest_call(c, 0x027DE780, {model + 0x14, uint32_t(ld8(model + kBufferIndex))});
    c->r[3] = model;
}
inline void close_last() {
    if (!g_rm.open || g_rm.calls.empty()) return;
    if (g_mstats.blended != g_rm.blended_at_note) g_rm.calls.back().blended = true;
}
inline void note_pairs(uint32_t model, Call& k) {
    k.pairs_at = (uint32_t)g_rm.pairs.size();
    auto add = [&](uint32_t pair) {
        if (!pair) return;
        for (uint32_t i = k.pairs_at; i < g_rm.pairs.size(); i++)
            if (g_rm.pairs[i].first == pair) return;
        g_rm.pairs.emplace_back(pair, ld32(pair + kPairActive));
    };
    const int32_t count = (int32_t)ld32(model + kLightingCount);
    const uint32_t pages = ld32(model + kPages), storage = ld32(model + kPages + 4);
    for (int32_t p = 0; storage && p < count && p < 64; p++) add(storage + kPageSize * ((uint32_t)p < pages ? p : 0));
    if (!ld8(model + kFinishDisabled)) add(ld32(model + kFinishObject));
    k.pairs_n = (uint32_t)g_rm.pairs.size() - k.pairs_at;
}
inline void set_pairs(const Call& k) {
    for (uint32_t i = k.pairs_at; i < k.pairs_at + k.pairs_n; i++) {
        const uint32_t pair = g_rm.pairs[i].first, active = g_rm.pairs[i].second;
        st32(pair + kPairActive, active);
        st32(pair + kPairPrevious, active == 0);
        g_rm.pairs_set++;
    }
}
inline void drain(Cpu* c) {
    const uint32_t q = ld32(GD(kFrameQueuePtr));
    if (q < 0x10000000 || q >= 0x50000000) return;
    st8(q + kQueueCompleted, 0);
    Cpu cc = *c;
    guest_call(&cc, 0x027F9994, {q});
    st8(q + kQueueCompleted, 0);
    g_rm.drains++;
}

// hook_027F55FC (logic pass, a model interp blends or draws exact): before anything else
inline void note(Cpu* c) {
    if (g_hold || !replay_draws::stage1()) return;
    if (!g_rm.open) {
        g_rm.calls.clear();
        g_rm.words.clear();
        g_rm.pairs.clear();
        g_rm.projs.clear();
        g_rm.open = true;
        g_rm.valid = false;
    }
    close_last();
    const uint32_t model = c->r[3];
    const uint32_t jnt = ld32(model + kMdlJoints);
    const uint32_t mtx = jnt ? ld32(jnt + kJntMtx) : 0;
    const uint32_t n = jnt ? ld16(jnt + kJntNum) : 0;
    g_rm.blended_at_note = g_mstats.blended;
    if (!mtx || n == 0 || n > (uint32_t)kMaxJoints) return;
    Call k{model, jnt, mtx, n, ld8(model + kBufferIndex), sploosh_marker_cell(g_sploosh_markers, model)};
    k.words_at = (uint32_t)g_rm.words.size();
    const uint32_t* w = (const uint32_t*)ppc_ptr(mtx);
    g_rm.words.insert(g_rm.words.end(), w, w + 12 * n);
    note_pairs(model, k);
    {
        Proj p;
        memcpy(p.data(), ppc_ptr(GD(kProjection)), sizeof p);
        if (g_rm.projs.empty() || g_rm.projs.back() != p) g_rm.projs.push_back(p);
        k.proj = (uint32_t)g_rm.projs.size() - 1;
    }
    g_rm.calls.push_back(k);
}

// the logic pass's per-frame function returned: the list is complete
inline void logic_done() {
    if (!replay_draws::stage1()) return;
    if (!g_rm.open) {  // (no model drawn)
        g_rm.calls.clear();
        g_rm.words.clear();
        g_rm.pairs.clear();
        g_rm.projs.clear();
    }
    g_rm.camera = view_drawn_this_pass() ? last_camera() : 0;
    g_rm.camera_id = g_rm.camera ? ld32(g_rm.camera + 4) : 0;
    memcpy(g_rm.view, ppc_ptr(GD(kView)), sizeof g_rm.view);
    memcpy(g_rm.proj.data(), ppc_ptr(GD(kProjection)), sizeof g_rm.proj);
    close_last();
    g_rm.open = false;
    g_rm.valid = true;
    std::unordered_map<uint32_t, uint32_t> count;
    for (const Call& k : g_rm.calls) count[k.jnt]++;
    for (Call& k : g_rm.calls) {
        g_rm.logic_calls++;
        if (k.blended) g_rm.logic_blended++;
        if (count[k.jnt] > 1) k.multi = true;
    }
    static uint64_t steps = 0;
    if (++steps % 300 == 0) LOG("[replaydraws] %s", report().c_str());
}

// a replayed in-between, after its per-frame function (before the painter's calls)
inline void replay(Cpu* c) {
    if (!replay_draws::stage1() || !g_rm.valid || !replay_draws::replaying()) return;
    const bool record = record_pass();
    g_rm.passes++;
    // the camera at this pass
    if (g_rm.camera && ld32(g_rm.camera + 4) == g_rm.camera_id) {
        Cpu k = *c;
        k.r[3] = g_rm.camera;
        g_blend_draw = blended_hold();
        hook_024FFC40(&k);  // (hook_024FFC18 draws no focus lines while replay_draws::replaying())
        g_blend_draw = false;
        g_rm.cam_drawn++;
    }
    const bool moved = memcmp(g_rm.view, ppc_ptr(GD(kView)), sizeof g_rm.view) != 0;
    if (moved) g_rm.cam_moved++;
    Proj now_proj;
    memcpy(now_proj.data(), ppc_ptr(GD(kProjection)), sizeof now_proj);
    g_patching = true;
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> finals;
    std::unordered_map<uint32_t, bool> saved_final;
    Cpu cc = *c;
    for (const Call& k : g_rm.calls) {
        if (k.marker_cell) { g_rm.sploosh++; continue; }
        if (!record && !k.blended && !moved) continue;  // (the logic pass's bytes are this pass's bytes)
        if (ld32(k.model + kMdlJoints) != k.jnt || ld32(k.jnt + kJntMtx) != k.mtx || ld16(k.jnt + kJntNum) != k.n) {
            g_rm.changed++;
            continue;
        }
        if (k.multi) {
            g_rm.multi++;
            if (!saved_final[k.jnt]) {
                saved_final[k.jnt] = true;
                const uint32_t* w = (const uint32_t*)ppc_ptr(k.mtx);
                finals.emplace_back(k.mtx, std::vector<uint32_t>(w, w + 12 * k.n));
            }
            memcpy(ppc_ptr(k.mtx), g_rm.words.data() + k.words_at, 48 * k.n);
        }
        st8(k.model + kBufferIndex, k.index_before);
        set_pairs(k);
        // a call that ran with its own projection on the logic pass (the sky layer's) runs with it again: this pass's
        // projection with the rows the logic call's own projection changed
        const Proj& own = g_rm.projs[k.proj];
        const bool own_proj = own != g_rm.proj;
        if (own_proj) {
            uint32_t* gp = (uint32_t*)ppc_ptr(GD(kProjection));
            for (int r = 0; r < 4; r++)
                if (memcmp(&own[4 * r], &g_rm.proj[4 * r], 16) != 0) memcpy(gp + 4 * r, &own[4 * r], 16);
            g_rm.own_proj++;
        }
        {
            std::lock_guard<std::mutex> lk(g_ubo_mu);
            g_ubo_done[k.model]++;  // (the job this viewCalc queues skips; the update runs here)
        }
        const uint32_t blended = g_mstats.blended;
        cc.r[3] = k.model;
        hook_027F55FC(&cc);
        if (g_mstats.blended != blended) {
            // the hook ran the update itself (and told the job to skip once more): ours is not needed
            std::lock_guard<std::mutex> lk(g_ubo_mu);
            auto it = g_ubo_done.find(k.model);
            if (it != g_ubo_done.end() && --it->second == 0) g_ubo_done.erase(it);
        } else {
            cc.r[3] = k.model;
            ubo_update(&cc);  // drawn exact: its update now, on the exact matrices
        }
        if (own_proj) memcpy(ppc_ptr(GD(kProjection)), now_proj.data(), sizeof now_proj);
        g_rm.patched++;
        if (record) g_rm.recorded++;
    }
    g_patching = false;
    for (auto& f : finals) memcpy(ppc_ptr(f.first), f.second.data(), 4 * f.second.size());
    replay_draws::shadow_rerun(c);  // (the shadow prepass at this pass's camera)
    drain(c);                       // (the queued uploads land before the painter)
}

inline std::string report() {
    char b[512];
    snprintf(b, sizeof b, "models: logic calls %.1f (blended %.1f) per step, patched %.1f per replayed pass (record pass "
             "%.1f), multi-call %llu, sploosh markers %llu, changed %llu; camera drawn on %llu of %llu replayed passes "
             "(view moved %llu), pairs set back %.1f per pass, drains %llu, own-projection calls %.1f per pass",
             g_rm.logic_calls / 300.0, g_rm.logic_blended / 300.0, g_rm.passes ? double(g_rm.patched) / g_rm.passes : 0.0,
             g_rm.recorded / 300.0, (unsigned long long)g_rm.multi, (unsigned long long)g_rm.sploosh,
             (unsigned long long)g_rm.changed, (unsigned long long)g_rm.cam_drawn, (unsigned long long)g_rm.passes,
             (unsigned long long)g_rm.cam_moved, g_rm.passes ? double(g_rm.pairs_set) / g_rm.passes : 0.0,
             (unsigned long long)g_rm.drains, g_rm.passes ? double(g_rm.own_proj) / g_rm.passes : 0.0);
    g_rm.logic_calls = g_rm.logic_blended = g_rm.multi = g_rm.sploosh = g_rm.patched = g_rm.recorded = g_rm.passes = 0;
    g_rm.cam_drawn = g_rm.cam_moved = g_rm.pairs_set = g_rm.drains = g_rm.own_proj = g_rm.changed = 0;
    return b;
}

}  // namespace replay_models
}  // namespace interp
