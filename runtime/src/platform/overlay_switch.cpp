// SwitchWakerHD (this fork): the settings overlay's Switch parts, registered through overlay::ext
// (overlay_switch.h).
#include <algorithm>  // (local) std::clamp (Night mode)
#include <string>
#include "overlay_switch.h"

#include <switch.h>

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <atomic>
#include <mutex>
#include <sys/stat.h>  // (local) dev saves: mkdir

#include "imgui.h"
#include "guest_addr.h"
#include "../gfx/switch_renderer.h"
#include "../build_info.h"
#include "../input.h"
#include "../interp.h"
#include "../mods/mods.h"
#include "../mods/warps.h"
#include "../motion/motion.h"
#include "../hle/olv_park.h"
#include "../input_map.h"
#include "../overlay/extensions.h"
#include "../overlay/release_gate.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../overlay/text_entry.h"  // (local) dev save notes: the Switch keyboard
#include "../savestate.h"  // (local) dev saves
#include "../render_prof.h"
#include "../report_header.h"
#include "../rumble.h"
#include "../runtime.h"
#include "../screen_mode.h"
#include "background_shaders_switch.h"
#include "changes_tab_switch.h"
#include "debug_switch.h"
#include "mod_hud_switch.h"
#include "prepare_graphics_switch.h"
#include "settings_switch.h"
#include "shader_wait_switch.h"
#include "../menu_i18n.h"
#include "ui_text_switch.h"
#include "update_notice_switch.h"
#include "video_clips_switch.h"

namespace overlay_switch {
namespace {
using overlay::set_open;

// the overlay's widgets (overlay.cpp keeps its own in an unnamed namespace): the same look
double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void help(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s", text);
}
void heading(const char* text) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.95f, 0.85f, 1.0f));
    ImGui::SeparatorText(text);
    ImGui::PopStyleColor();
}
void note(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void note(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.70f, 0.78f, 0.84f, 1.0f));
    ImGui::TextWrappedV(fmt, ap);
    ImGui::PopStyleColor();
    va_end(ap);
}
void warn(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void warn(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
    ImGui::TextWrappedV(fmt, ap);
    ImGui::PopStyleColor();
    va_end(ap);
}
bool radio(const char* label, bool active, bool enabled = true) {
    ImGui::BeginDisabled(!enabled);
    bool clicked = ImGui::RadioButton(label, active) && !active;
    ImGui::EndDisabled();
    return clicked;
}
// a radio button whose own tooltip says what that choice does
bool radio_tip(const char* label, bool active, const char* tip, bool enabled = true) {
    const bool clicked = radio(label, active, enabled);
    help(tip);
    return clicked;
}
bool check(const char* label, bool value, bool* out, bool enabled = true) {
    ImGui::BeginDisabled(!enabled);
    bool v = value;
    bool changed = ImGui::Checkbox(label, &v);
    ImGui::EndDisabled();
    *out = v;
    return changed;
}
// a widget's label in the player's language with a fixed ImGui id, so the id does not change with the language
std::string lbl(const char* text, const char* id) { return std::string(text) + "##" + id; }
// motion::status() (upstream's English) in the player's language; a text not known here stays as it is
std::string gyro_status() {
    const ui_text::MenuTexts& m = ui_text::menu();
    std::string s = motion::status();
    static const std::string kStick = " The right stick is pushed: the game ignores the gyro until it is released.";
    const bool stick = s.size() > kStick.size() && s.compare(s.size() - kStick.size(), kStick.size(), kStick) == 0;
    if (stick) s.resize(s.size() - kStick.size());
    const char* t = s == "Receiving motion." ? m.gyroReceiving
                    : s.rfind("Receiving motion; calibrating", 0) == 0 ? m.gyroCalibrating
                    : s == "A controller with a gyro is connected, no motion yet." ? m.gyroNoMotion
                    : s.rfind("No connected controller has a gyro", 0) == 0 ? m.gyroNone
                    : s.rfind("Gyro off", 0) == 0 ? m.gyroOff
                                                  : nullptr;
    if (!t) return motion::status();
    return std::string(t) + (stick ? m.gyroStick : "");
}
// the gyro settings, saved as the Controls tab saves them (overlay.cpp save_gyro)
void save_gyro(const motion::Settings& g) {
    hostui::post([g] {
        motion::set_settings(g);
        for (const char* k : motion::kKeys) hostui::set(k, motion::value_of(g, k));
    });
}
// "Show developer options" (Dev tab): the Dev tab appears; saved as switchDevOptions, off by
// default. Only the menu: a debug server that is running keeps running either way.
std::atomic<int> g_dev{-1};  // -1: not read yet
}  // namespace

bool dev_options() {
    int v = g_dev.load(std::memory_order_relaxed);
    if (v < 0) {
        std::string s;
        v = hostui::get(switch_settings::kKeyDevOptions, s) && s == "1" ? 1 : 0;
        g_dev.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}
void set_dev_options(bool on) {
    g_dev.store(on ? 1 : 0, std::memory_order_relaxed);
    hostui::post([on] { hostui::set(switch_settings::kKeyDevOptions, on ? "1" : "0"); });
}
namespace {
}  // namespace

// Warp (mods/warps.h): the game's own scene change to the chosen stage, room and spawn point. The list stays
// hidden until the player ticks the box (not saved: it is off again at every start); the debug server's
// `warp` command does not need it.
void tab_warp() {
    const ui_text::MenuTexts& tx = ui_text::menu();
    static bool unlocked = false;
    warn("%s", tx.warpWarning);
    bool v;
    if (check(lbl(tx.warpUnlock, "warpunlock").c_str(), unlocked, &v)) unlocked = v;
    if (!unlocked) return;
    const char* cur = reinterpret_cast<const char*>(mem::ptr(GD(0x1046F0B0) + 0x5134));  // the start stage
    note(tx.warpNowIn, cur, mods::warp_pending() ? tx.warpPending : "");
    auto go = [](const mods::Warp& w) {
        mods::request_warp(w.stage, w.room, w.point);
        set_open(false);  // the game takes over: fade, load, spawn
    };
    heading(tx.warpMain);
    for (const mods::Warp& w : mods::kMainWarps) {
        char label[96];
        snprintf(label, sizeof label, "%s##main%s%d", w.label, w.stage, w.room);
        if (ImGui::Selectable(label)) go(w);
    }
    heading(tx.warpAll);
    for (const mods::Warp& w : mods::kAllWarps) {
        char label[96];
        int n = snprintf(label, sizeof label, tx.warpRoomPoint, w.stage, w.room, w.point);
        if (n >= 0 && size_t(n) < sizeof label) snprintf(label + n, sizeof label - size_t(n), "##all");
        if (ImGui::Selectable(label)) go(w);
    }
}

// ---- tabs (registered in register_ext, in this order): Picture, Controls, then Warp and
// Developer (hidden until "Show developer options" is ticked)

// Picture: resolution per mode, colours and effects
void tab_picture() {
    using namespace switch_settings;
    const ui_text::MenuTexts& tx = ui_text::menu();
    // first, as the most useful thing here: it removes the black or late-appearing effects of places seen the first
    // time. One text, below its button (in the game's language, ui_text_switch.cpp); the button says where a sweep stands
    if (prepare_graphics::ui_section()) set_open(false);  // platform/prepare_graphics_ui_switch.cpp
    // one picture profile per mode (as SwitchWaker): the one shown starts as the active mode's
    heading(tx.resolution);
    static int edit = -1;
    const int active = active_mode();
    if (edit < 0) edit = active;
    for (int m = 0; m < kModes; m++) {
        if (m) ImGui::SameLine();
        std::string label = m == kDocked ? tx.docked : tx.handheld;
        if (m == active) label += tx.active;
        if (radio(lbl(label.c_str(), kDocked == m ? "docked" : "handheld").c_str(), edit == m)) edit = m;
    }
    help(tx.modeHelp);
    const ResProfile rp = res_profile(edit);
    // (local, resolution by name) the 3D scene's size; the picture on screen is 1920x1080 at each of them. The profile
    // holds one of these (settings_switch.cpp snaps a saved 0.75 up to 720p, anything above 1.5 down to 1080p)
    for (int i = 0; i < kResLevels; i++) {
        if (i) ImGui::SameLine();
        const float s = kResLevelScales[i];
        if (radio(kResLevelNames[i], res_level(rp.scale) == i))
            hostui::post([m = edit, rp, s] { set_res_profile(m, {s, rp.dynamic}); });
    }
    bool dyn;
    if (check(lbl(tx.dynamicRes, "dynres").c_str(), rp.dynamic, &dyn))
        hostui::post([m = edit, rp, dyn] { set_res_profile(m, {rp.scale, dyn}); });
    help(tx.dynamicResHelp);
    if (edit != active) note("%s", edit == kDocked ? tx.appliesDocked : tx.appliesHandheld);
    else {
        // the 3D scene's size in use (dynamic resolution may have it below the chosen level)
        const float now = gfxsw::dynamic_res_scale();
        note(tx.resNow, unsigned(1280.0f * now + 0.5f), unsigned(720.0f * now + 0.5f));
    }

    // (local, 2026-12-05) the frame rate, right after the resolution (was the bottom "Experimental features"
    // section with its outdated overclock warning)
    heading(tx.frameRateHeading);
    {
        // the upstream 60 fps modes (the Switch 1's screen is 60 Hz: 60 fps only)
        //  the Switch 2 also offers 40 and 120 fps interpolation (240 dropped 5 Dec: the screens top out at 120 Hz).
        const int m = interp::mode();
        auto choose = [](int mode, int fps = 60) {
            hostui::post([mode, fps] {
                if (mode == 1) interp::set_fps(fps);
                interp::set_mode(mode);
                // (local) saved (switch_settings::kKeyFrameRate), applied at the next start
                hostui::set(switch_settings::kKeyFrameRate, mode == 2 ? std::string("true60") : std::to_string(mode == 1 ? fps : 30));
                LOG("[interp] frame rate mode from the Switch tab: %s (saved)", interp::mode_name());
            });
        };
        if (radio_tip(lbl(tx.fps30, "interp0").c_str(), m == 0, tx.fps30Tip)) choose(0);
        ImGui::SameLine();
        if (radio_tip(lbl(tx.fpsInterp, "interp1").c_str(), m == 1 && interp::fps() == 60, tx.fpsInterpTip)) choose(1);
        // (this fork, 2026-12-09) True 60 (experimental) is a developer option now: the old mechanism upstream retired
        // in #407 ("broken in many places"). Shown with developer options on, or while it is the setting.
        if (dev_options() || m == 2) {
            ImGui::SameLine();
            if (radio_tip(lbl(tx.fpsTrue60, "interp2").c_str(), m == 2, tx.fpsTrue60Tip)) choose(2);
        }
#ifdef __SWITCH2__
        // (local) 40 fps: 3 refreshes per frame on the 120 Hz screen (backend.cpp asks the display for 120 Hz)
        if (radio_tip("40 fps##interp40", m == 1 && interp::fps() == 40,
                      "Frame interpolation at 40 fps: steady and lighter on the battery.")) choose(1, 40);
        ImGui::SameLine();
        if (radio_tip("120 fps##interp120", m == 1 && interp::fps() == 120,
                      "Frame interpolation at 120 fps.")) choose(1, 120);
        // (local, 2026-12-05) no 240 fps: the handheld screen and docked output both top out at 120 Hz (a saved 240
        // is read as 120: settings_switch.cpp)
#endif
        help(tx.fpsModesHelp);
        if (m == 1) {
            bool paced;
            if (check(lbl(tx.keepSpeed, "paced").c_str(), interp::paced_interpolation(), &paced, !getenv("WWHD_INTERP_PACED")))
                hostui::post([paced] {
                    interp::set_paced_interpolation(paced);
                    LOG("[interp] keep game speed from the Switch tab: %s (not saved)", paced ? "on" : "off");
                });
            help(tx.keepSpeedHelp);
            if (float share = interp::paced_drawn_share(); share >= 0)
                note(tx.drawnLately, share * 100.0f);
        }
    }
    // (local, 2026-12-05) the frame rate counter, directly under the frame rate (it was after Night mode)
    {
        heading(tx.fpsHeading);
        const char* const modes[] = {tx.fpsOff, tx.fpsRate, tx.fpsLoad};
        const int fm = gfxsw::fps_overlay_mode();
        const int shown = dev_options() || fm == 2 ? 3 : 2;  // "and load" is a diagnostic: with developer options
        for (int i = 0; i < shown; i++) {
            if (i) ImGui::SameLine();
            const char* const tips[] = {tx.fpsOffTip, tx.fpsRateTip, tx.fpsLoadTip};
            char id[8];
            snprintf(id, sizeof id, "fps%d", i);
            if (radio_tip(lbl(modes[i], id).c_str(), fm == i, tips[i])) {
                gfxsw::set_fps_overlay_mode(i);
                hostui::post([i] { hostui::set(kKeyFpsCounter, std::to_string(i)); });
            }
        }
        help(tx.fpsHelp);
    }

    heading(tx.colours);
    gfxsw::PictureGrade g = gfxsw::picture_grade_now();
    bool changed = false, done = false;
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    changed |= ImGui::SliderFloat(lbl(tx.exposure, "exposure").c_str(), &g.exposure, 0.5f, 1.5f, "%.2f");
    done |= ImGui::IsItemDeactivatedAfterEdit();
    help(tx.exposureHelp);
    changed |= ImGui::SliderFloat(lbl(tx.contrast, "contrast").c_str(), &g.contrast, 0.5f, 2.0f, "%.2f");
    done |= ImGui::IsItemDeactivatedAfterEdit();
    changed |= ImGui::SliderFloat(lbl(tx.saturation, "saturation").c_str(), &g.saturation, 0.0f, 2.0f, "%.2f");
    done |= ImGui::IsItemDeactivatedAfterEdit();
    {
        // (local, 2026-12-07) vibrance 0..100% (saved 0..1): muted colours more vivid, strong ones nearly unchanged
        float pct = g.vibrance * 100.0f;
        if (ImGui::SliderFloat(lbl(tx.vibrance, "vibrance").c_str(), &pct, 0.0f, 100.0f, "%.0f%%")) {
            g.vibrance = std::clamp(std::round(pct) / 100.0f, 0.0f, 1.0f);
            changed = true;
        }
        done |= ImGui::IsItemDeactivatedAfterEdit();
        help(tx.vibranceHelp);
    }
    changed |= ImGui::SliderFloat(lbl(tx.gamma, "gamma").c_str(), &g.gamma, 0.5f, 2.0f, "%.2f");
    done |= ImGui::IsItemDeactivatedAfterEdit();
    help(tx.gammaHelp);
    ImGui::PopItemWidth();
    if (changed) gfxsw::set_picture_grade(g);
    if (ImGui::Button(lbl(tx.originalColours, "origcolours").c_str())) {
        gfxsw::set_picture_grade(gfxsw::PictureGrade{});
        done = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(lbl(tx.vivid, "vivid").c_str())) {
        gfxsw::set_picture_grade(gfxsw::PictureGrade{0.85f, 1.3f, 1.1f, 1.0f});
        done = true;
    }
    if (done) hostui::post([] { save_picture(); });
    {
        // texture sharpness at an angle: 1x (off, the default) to 16x; saved as switchAnisoLevel
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tx.anisoLabel);
        const int cur = gfxsw::aniso_level();
        for (int n : {1, 2, 4, 8, 16}) {
            ImGui::SameLine();
            char label[16];
            snprintf(label, sizeof label, "%dx##aniso", n);
            if (radio_tip(label, cur == n, n == 1 ? tx.anisoOffTip : tx.anisoTip)) {
                gfxsw::set_aniso_level(n);
                hostui::post([n] { hostui::set(kKeyAnisoLevel, aniso_level_setting(n)); });
            }
        }
    }
    {
        bool v;
        if (check(lbl(tx.fxaa, "fxaa").c_str(), gfxsw::fxaa(), &v)) {
            gfxsw::set_fxaa(v);
            hostui::post([v] { hostui::set(kKeyFxaa, v ? "1" : "0"); });
        }
        help(tx.fxaaHelp);
    }
    {
        // (local, item 7 phase 2) the upscaler below 1080p: Stretch, FSR 1, SGSR (the default); saved as switchUpscaler
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tx.upscalerLabel);
        const int cur = gfxsw::upscaler();
        const char* names[] = {tx.upscalerStretch, "FSR 1", "SGSR"};
        const char* tips[] = {tx.upscalerStretchTip, tx.upscalerFsrTip, tx.upscalerSgsrTip};
        for (int n = 0; n < 3; n++) {
            ImGui::SameLine();
            char id[16];
            snprintf(id, sizeof id, "upscaler%d", n);
            if (radio_tip(lbl(names[n], id).c_str(), cur == n, tips[n])) {
                gfxsw::set_upscaler(n);
                hostui::post([n] { hostui::set(kKeyUpscaler, std::to_string(n)); });
            }
        }
    }
    {
        // (local, item 7) sharpening before the HUD: Off (the default), Low, Medium, High; saved as switchSharpen
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tx.sharpenLabel);
        const int cur = gfxsw::sharpen_level();
        const char* names[] = {tx.sharpenOff, tx.sharpenLow, tx.sharpenMedium, tx.sharpenHigh};
        const char* tips[] = {tx.sharpenOffTip, tx.sharpenTip, tx.sharpenTip, tx.sharpenTip};
        for (int n = 0; n < 4; n++) {
            ImGui::SameLine();
            char id[16];
            snprintf(id, sizeof id, "sharpen%d", n);
            if (radio_tip(lbl(names[n], id).c_str(), cur == n, tips[n])) {
                gfxsw::set_sharpen_level(n);
                hostui::post([n] { hostui::set(kKeySharpen, std::to_string(n)); });
            }
        }
    }
    {
        bool v;
        if (check(lbl(tx.bloom, "bloom").c_str(), gfxsw::bloom(), &v)) {
            gfxsw::set_bloom(v);
            hostui::post([v] { hostui::set(kKeyBloom, v ? "1" : "0"); });
        }
        help(tx.bloomHelp);
    }
    {
        bool v;
        if (check(lbl(tx.blur, "blur").c_str(), gfxsw::distance_blur(), &v)) {
            gfxsw::set_distance_blur(v);
            hostui::post([v] { hostui::set(kKeyDistanceBlur, v ? "1" : "0"); });
        }
        help(tx.blurHelp);
    }
    {
        // the shadow maps' size (gfxsw::shadow_scale); saved as switchShadowScale ("0.5", "1" the default, or "2")
        const float cur = gfxsw::shadow_scale();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tx.shadowLabel);
        struct Q { float f; const char* label; const char* tip; const char* id; };
        const Q quals[] = {{0.5f, tx.shadowFast, tx.shadowFastTip, "shadowq0"},
                           {1.0f, tx.shadowOriginal, tx.shadowOriginalTip, "shadowq1"},
                           {2.0f, tx.shadowHigh, tx.shadowHighTip, "shadowq2"}};
        for (const Q& q : quals) {
            ImGui::SameLine();
            if (radio_tip(lbl(q.label, q.id).c_str(), std::fabs(cur - q.f) < 0.01f, q.tip)) {
                gfxsw::set_shadow_scale(q.f);
                hostui::post([f = q.f] { hostui::set(kKeyShadowScale, f < 1 ? "0.5" : f > 1 ? "2" : "1"); });
            }
        }
    }
    {
        // ambient occlusion on (the game's own look, the default) or off; saved as switchAmbientOcclusion
        bool on;
        if (check(lbl(tx.ao, "ao").c_str(), !gfxsw::skip_ao(), &on)) {
            gfxsw::set_skip_ao(!on);
            hostui::post([on] { hostui::set(kKeyAmbientOcclusion, on ? "1" : "0"); });
        }
        help(tx.aoHelp);
    }
    {
        // (hd-textures, local test branch) HD 2D art: upscaled HUD, menus, map and fonts from sdmc:/switch/wwhd/hd2d/2x
        // or /4x; Off by default, a size greyed out while its folder holds no replacements; switches live. Saved as
        // switchHd2d ("0", "2" or "4")
        const int cur = gfxsw::hd2d(), files2 = gfxsw::hd2d_pack_files(2), files4 = gfxsw::hd2d_pack_files(4);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("HD 2D art:");
        struct Q { int scale; const char* label; const char* tip; bool enabled; const char* id; };
        const Q qs[] = {{0, "Off", "The game's own 2D pictures.", true, "hd2d0"},
                        {2, "2x", "Pictures upscaled to twice their size: sharp at 1080p.", files2 > 0, "hd2d2"},
                        {4, "4x", "Pictures upscaled to four times their size: for 4K; more memory.", files4 > 0, "hd2d4"}};
        for (const Q& q : qs) {
            ImGui::SameLine();
            if (radio_tip(lbl(q.label, q.id).c_str(), cur == q.scale, q.tip, q.enabled)) {
                gfxsw::set_hd2d(q.scale);
                hostui::post([sc = q.scale] { hostui::set(kKeyHd2d, sc == 4 ? "4" : sc == 2 ? "2" : "0"); });
            }
        }
        if (files2 > 0 || files4 > 0)
            help("Sharper HUD, menus, map and text: the upscaled pictures in switch/wwhd/hd2d on the SD card replace the "
                 "game's own as they are loaded.");
        else
            help("Needs an HD 2D art pack in switch/wwhd/hd2d/2x or 4x on the SD card (none found).");
    }
    {
        // (v0.5.0 trial) HD world textures: upscaled 3D world textures (ground, buildings, characters, props) from the
        // packs' 3d folders, a choice apart from the 2D art's; Off by default, a size greyed out while its 3d folder is
        // empty; switches live. Saved as switchHd2d3d ("0", "2" or "4"). 4x only with developer options (or while it
        // is the setting): on the console it looked no different from 2x for about four times the memory (Tyson, 7 Dec)
        const int cur = gfxsw::hd2d_3d(), files2 = gfxsw::hd2d_pack_3d_files(2), files4 = gfxsw::hd2d_pack_3d_files(4);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("HD world textures (trial):");
        struct Q { int scale; const char* label; const char* tip; bool enabled; const char* id; };
        const Q qs[] = {{0, "Off", "The game's own world textures.", true, "hd3d0"},
                        {2, "2x", "World textures upscaled to twice their size.", files2 > 0, "hd3d2"},
                        {4, "4x", "(Developer option) World textures upscaled to four times their size: about four "
                                  "times the memory of 2x.", files4 > 0, "hd3d4"}};
        for (const Q& q : qs) {
            if (q.scale == 4 && !dev_options() && cur != 4) continue;
            ImGui::SameLine();
            if (radio_tip(lbl(q.label, q.id).c_str(), cur == q.scale, q.tip, q.enabled)) {
                gfxsw::set_hd2d_3d(q.scale);
                hostui::post([sc = q.scale] { hostui::set(kKeyHd2d3d, sc == 4 ? "4" : sc == 2 ? "2" : "0"); });
            }
        }
        if (files2 > 0 || files4 > 0)
            help("A trial: sharper ground, buildings, characters and props where the packs have them (so far only some "
                 "places). Uses more memory than the 2D art.");
        else
            help("Needs world textures in switch/wwhd/hd2d/2x/3d or 4x/3d on the SD card (none found).");
    }
    {
        // (local) Night mode: a warm tint with less blue light for night sessions; also in the + Shortcuts popup
        bool on;
        if (check(lbl("Night mode:", "night").c_str(), gfxsw::night_mode(), &on)) {
            gfxsw::set_night_mode(on);
            hostui::post([on] { hostui::set(kKeyNightMode, on ? "1" : "0"); });
        }
        help("Warms the picture and cuts blue light, for playing at night. Also on the Shortcuts popup (+ in this menu).");
        // a float slider, as the colour sliders (their thin handle; an int slider of 10 values has a handle a tenth of
        // its width), kept to steps of 10%: a move goes to the next step in its direction
        const int cur = std::clamp((gfxsw::night_strength() + 5) / 10 * 10, 10, 100);
        float pct = float(cur);
        // on the switch's row, after "Night mode:"
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
        if (ImGui::SliderFloat("##nightwarmth", &pct, 10.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
            int next = int(std::lround(pct / 10.0f)) * 10;
            if (next == cur && pct != float(cur)) next = cur + (pct > float(cur) ? 10 : -10);
            next = std::clamp(next, 10, 100);
            if (next != cur) {
                gfxsw::set_night_strength(next);
                hostui::post([next] { hostui::set(kKeyNightStrength, std::to_string(next)); });
            }
        }
        help("How strong Night mode is, in steps of 10%.");
    }
    {
        // (#38) video clips: the Capture button held records the last 30 s; 96 MiB of memory, off by default
        heading(tx.clipsHeading);
        const video_clips::Availability a = video_clips::availability();
        bool on;
        if (check(lbl(tx.clips, "clips").c_str(), video_clips::enabled(), &on, a == video_clips::Availability::kAvailable))
            hostui::post([on] { video_clips::set_enabled(on); });
        help(tx.clipsHelp);
        if (a == video_clips::Availability::kNotApplication) note("%s", tx.clipsNotApplication);
        else if (a == video_clips::Availability::kOtherTitle) note("%s", tx.clipsOtherTitle);
        else if (a == video_clips::Availability::kUnsupported) note("%s", tx.clipsUnsupported);
        else if (video_clips::failed()) warn("%s", tx.clipsFailed);
        else if (video_clips::recording() && !video_clips::enabled()) note("%s", tx.clipsKeptUntilRestart);
    }
}

// Controls: rumble and gyro aiming
void tab_controller() {
    const ui_text::MenuTexts& tx = ui_text::menu();
    // the controller's motors follow the game's rumble requests (input_switch.cpp update_rumble; saved as
    // "rumble" as on the desktop)
    heading(tx.rumbleHeading);
    {
        bool v;
        if (check(lbl(tx.rumble, "rumble").c_str(), rumble::enabled(), &v)) {
            rumble::set_enabled(v);
            hostui::post([v] { hostui::set("rumble", v ? "1" : "0"); });
        }
        help(tx.rumbleHelp);
    }

    // gyro aiming with the controller's own motion sensors (input_switch.cpp feeds motion.h); the
    // Cemuhook and mouse sources of the desktop Controls tab make no sense on the console
    heading(tx.gyroHeading);
    {
        motion::Settings g = motion::settings(), before = g;
        bool v;
        if (check(lbl(tx.gyroAim, "gyroaim").c_str(), g.source == motion::kController, &v))
            g.source = v ? motion::kController : motion::kOff;
        help(tx.gyroAimHelp);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tx.turnBy);
        const char* const axes[] = {tx.axisPlayer, tx.axisYaw, tx.axisRoll};
        static_assert(sizeof axes / sizeof axes[0] == motion::kAxisModeCount, "a name per axis mode");
        for (int a = 0; a < motion::kAxisModeCount; a++) {
            ImGui::SameLine();
            if (radio(lbl(axes[a], motion::axis_id(a)).c_str(), g.tuning.axis == a)) g.tuning.axis = a;
        }
        help(tx.axisHelp);
        const float lo = motion::Tuning::kMinSensitivity, hi = motion::Tuning::kMaxSensitivity;
        ImGui::SetNextItemWidth(220);
        ImGui::SliderFloat(lbl(tx.sensX, "sensx").c_str(), &g.tuning.sensitivity_x, lo, hi, "%.2fx", ImGuiSliderFlags_Logarithmic);
        ImGui::SameLine(0, 16);
        if (check(lbl(tx.invert, "gyrox").c_str(), g.tuning.invert_x, &v)) g.tuning.invert_x = v;
        ImGui::SetNextItemWidth(220);
        ImGui::SliderFloat(lbl(tx.sensY, "sensy").c_str(), &g.tuning.sensitivity_y, lo, hi, "%.2fx", ImGuiSliderFlags_Logarithmic);
        ImGui::SameLine(0, 16);
        if (check(lbl(tx.invert, "gyroy").c_str(), g.tuning.invert_y, &v)) g.tuning.invert_y = v;
        if (ImGui::Button(lbl(tx.defaultSens, "defsens").c_str()))
            g.tuning.sensitivity_x = g.tuning.sensitivity_y = motion::Tuning::kDefaultSensitivity;
        ImGui::SameLine();
        if (ImGui::Button(lbl(tx.recalibrate, "recal").c_str())) motion::recalibrate();
        help(tx.recalibrateHelp);
        ImGui::TextUnformatted(gyro_status().c_str());
        if (!(g == before)) save_gyro(g);
    }
    // (this fork) the button style choice: the desktop Controls tab with its Prompts page is hidden on the Switch
    heading(menu_i18n::tr("Button style"));
    overlay::switch_prompts_rows();
    heading(tx.menuHeading);
    note("%s", tx.menuNote);
}

// Developer: tests and diagnostics, none of it for normal play
// (local) Dev saves (Dev tab, with developer options): 10 portable states of their own, kept apart from the
// player's 5 slots in states/dev/ (devNN.wwstate), each with a short note in devNN.txt beside it. Save, Load
// and Delete (pressed twice, as the Saves tab's) per row; the note is a text field that opens the Switch
// keyboard. Saving over a dev save keeps its note.
namespace devsaves {
constexpr int kCount = 10;
constexpr size_t kNoteSize = 49;  // 48 characters (the keyboard's limit)
std::string dir() { return ss::states_dir() + "/dev"; }
std::string path(int i, const char* ext) {
    char name[32];
    snprintf(name, sizeof name, "/dev%02d.%s", i, ext);
    return dir() + name;
}
std::string read_note(int i) {
    std::string out;
    if (FILE* f = fopen(path(i, "txt").c_str(), "rb")) {
        char buf[256];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        out.assign(buf, n);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    }
    return out;
}
void write_note(int i, const std::string& text) {
    mkdir(dir().c_str(), 0777);
    const std::string p = path(i, "txt");
    if (text.empty()) { remove(p.c_str()); return; }
    if (FILE* f = fopen(p.c_str(), "wb")) {
        fwrite(text.data(), 1, text.size(), f);
        fputc('\n', f);
        fclose(f);
    }
}
// status line ("Dev 3 saved"), set by the save's callback on the game thread
std::mutex g_status_mu;
std::string g_status;
double g_status_at = -100;
void status(const std::string& text) {
    std::lock_guard<std::mutex> lk(g_status_mu);
    g_status = text;
    g_status_at = now_s();
    LOG("[devsaves] %s", text.c_str());
}
std::atomic<bool> g_stale{true};  // re-read the files at the next frame

void section() {
    static int shown = -1;  // the tick box, saved as switchDevSaves
    if (shown < 0) {
        std::string v;
        shown = hostui::get(switch_settings::kKeyDevSaves, v) && v == "1" ? 1 : 0;
    }
    heading("Dev saves");
    bool v;
    if (check("Dev saves##devsaves", shown == 1, &v)) {
        shown = v ? 1 : 0;
        g_stale = true;
        hostui::post([v] { hostui::set(switch_settings::kKeyDevSaves, v ? "1" : "0"); });
    }
    help("Ten save states of your own for testing, kept apart from the Saves tab's slots (states/dev/ on the SD card).\n"
         "Choose a note to name one with the Switch keyboard. Saving over a dev save keeps its note.");
    if (shown != 1) return;

    static ss::SlotInfo info[kCount + 1];
    static char notes[kCount + 1][kNoteSize];
    static double read_at = -100;
    const double t = now_s();
    if (g_stale.exchange(false) || t - read_at > 1.0) {
        read_at = t;
        for (int i = 1; i <= kCount; i++) {
            info[i] = ss::file_info(path(i, "wwstate"));
            const std::string n = read_note(i);
            snprintf(notes[i], kNoteSize, "%s", n.c_str());
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_status_mu);
        if (!g_status.empty() && t - g_status_at < 6.0) note("%s", g_status.c_str());
    }
    static int armed = 0;  // Delete pressed once: asks for 3 seconds
    static double armed_at = 0;
    if (armed && ImGui::GetTime() - armed_at > 3.0) armed = 0;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float pad = st.FramePadding.x * 2;
    const float dw = std::max(ImGui::CalcTextSize("Delete").x, ImGui::CalcTextSize("Sure?").x) + pad;
    const float buttons = ImGui::CalcTextSize("Save").x + ImGui::CalcTextSize("Load").x + pad * 2 + dw + st.ItemSpacing.x * 2;
    const float margin = st.ItemSpacing.x * 2;  // clear of the scroll bar at the right
    for (int i = 1; i <= kCount; i++) {
        const ss::SlotInfo& s = info[i];
        ImGui::PushID(1000 + i);
        ImGui::Separator();
        // line 1: the name, the date and place, the buttons at the right
        const float x0 = ImGui::GetCursorPosX(), avail = ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Dev %d", i);
        ImGui::SameLine(x0 + ImGui::CalcTextSize("Dev 10").x + st.ItemSpacing.x * 3);
        if (!s.used) ImGui::TextDisabled("empty");
        else {
            std::string d = s.when + (s.area.empty() ? "" : "  -  " + s.area);
            if (!s.compatible) d += "  (incompatible)";
            ImGui::TextUnformatted(d.c_str());
        }
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), x0 + avail - buttons - margin));
        if (ImGui::Button("Save")) {
            mkdir(dir().c_str(), 0777);
            status(std::string("Dev ") + std::to_string(i) + ": saving...");
            ss::request_save_portable_file(path(i, "wwstate"), [i](bool ok, const std::string& why) {
                status(std::string("Dev ") + std::to_string(i) + (ok ? " saved" : " not saved: " + why));
                g_stale = true;
            });
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!s.used || !s.compatible);
        if (ImGui::Button("Load")) {
            status(std::string("Dev ") + std::to_string(i) + ": loading");
            ss::request_load_portable_file(path(i, "wwstate"), [i](bool ok, const std::string& why) {
                if (!ok) status(std::string("Dev ") + std::to_string(i) + " not loaded: " + why);
            });
            set_open(false, overlay::OpenReason::LoadSlot);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        {
            // pressed twice, as the Saves tab's: a fixed ID keeps the focus when the text changes; one width for both
            ImGui::BeginDisabled(!s.used && notes[i][0] == 0);
            char dl[48];
            snprintf(dl, sizeof dl, "%s###devdelete", armed == i ? "Sure?" : "Delete");
            if (ImGui::Button(dl, ImVec2(dw, 0))) {
                if (armed == i) {
                    armed = 0;
                    remove(path(i, "wwstate").c_str());
                    remove(path(i, "txt").c_str());
                    status(std::string("Dev ") + std::to_string(i) + " deleted");
                    g_stale = true;
                } else {
                    armed = i;
                    armed_at = ImGui::GetTime();
                }
            }
            ImGui::EndDisabled();
        }
        // line 2: the note across the full width; choosing it opens the Switch keyboard (text_entry::field)
        ImGui::BeginDisabled(!s.used);
        ImGui::SetNextItemWidth(-margin);  // to the buttons' right edge
        if (text_entry::field("##devnote", notes[i], kNoteSize, 0, s.used ? "Add a note" : nullptr)) {
            write_note(i, notes[i]);
            status(std::string("Dev ") + std::to_string(i) + " note saved");
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::Separator();
}
}  // namespace devsaves

// (local, 9 Dec 2026) Flicker spots (Dev tab, with developer options): one button saves a portable state where the
// game stands (states/flicker/spotNNN.wwstate, the next free number, no limit) and spotNNN.txt beside it: the time,
// the stage, handheld or docked; then a note for the last spot (the Switch keyboard), added to its .txt. The PC
// side fetches them all (records/tools_local/flicker_spots.py) for the shadow flicker review.
namespace flickerspots {
constexpr size_t kNoteSize = 49;
std::string dir() { return ss::states_dir() + "/flicker"; }
std::string path(int n, const char* ext) {
    char name[32];
    snprintf(name, sizeof name, "/spot%03d.%s", n, ext);
    return dir() + name;
}
bool exists(const std::string& p) {
    FILE* f = fopen(p.c_str(), "rb");
    if (f) fclose(f);
    return f != nullptr;
}
int next_free() {
    for (int n = 1; n < 1000; n++)
        if (!exists(path(n, "wwstate")) && !exists(path(n, "txt"))) return n;
    return 0;
}
void append(int n, const std::string& line) {
    if (FILE* f = fopen(path(n, "txt").c_str(), "ab")) {
        fwrite(line.data(), 1, line.size(), f);
        fputc('\n', f);
        fclose(f);
    }
}
std::mutex g_mu;
std::string g_status;
int g_last = 0;  // the last spot logged this session (its note field)
int g_count = -1;

void section() {
    heading("Flicker spots");
    help("Saw shadows flicker? Log spot saves a state where you stand (states/flicker/ on the SD card, no limit) with "
         "the time and place. Then type what flickered in the note (which shadow, how often, camera moving or not).");
    if (g_count < 0) {  // the spots already on the card, once
        g_count = 0;
        for (int n = 1; n < 1000; n++)
            if (exists(path(n, "wwstate"))) g_count++;
    }
    if (ImGui::Button("Log spot##flickerspot")) {
        mkdir(dir().c_str(), 0777);
        const int n = next_free();
        if (n) {
            const time_t t = time(nullptr);
            char when[64];
            strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&t));
            const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
            append(n, std::string("spot ") + std::to_string(n) + "\nwhen " + when + "\nstage " + mods::current_stage() +
                          "\nmode " + (docked ? "docked" : "handheld") + "\nshadow " + shadow_debug::brief());
            {
                std::lock_guard<std::mutex> lk(g_mu);
                g_status = "Spot " + std::to_string(n) + ": saving...";
                g_last = n;
            }
            LOG("[flicker] spot %d: saving at stage %s (%s)", n, mods::current_stage().c_str(), docked ? "docked" : "handheld");
            ss::request_save_portable_file(path(n, "wwstate"), [n](bool ok, const std::string& why) {
                const ss::SlotInfo info = ss::file_info(path(n, "wwstate"));
                if (ok) append(n, "area " + info.area);
                else append(n, "not saved: " + why);
                std::lock_guard<std::mutex> lk(g_mu);
                g_status = "Spot " + std::to_string(n) + (ok ? " saved" + (info.area.empty() ? "" : " (" + info.area + ")")
                                                              : " not saved: " + why);
                if (ok) g_count++;
                LOG("[flicker] %s", g_status.c_str());
            });
        } else {
            std::lock_guard<std::mutex> lk(g_mu);
            g_status = "999 spots: fetch them to the PC and delete some";
        }
    }
    ImGui::SameLine();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        ImGui::Text("%d on the card%s%s", g_count, g_status.empty() ? "" : ". ", g_status.c_str());
    }
    static char text[kNoteSize] = "";
    static int text_for = 0;
    int last;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        last = g_last;
    }
    if (last != text_for) {
        text[0] = 0;
        text_for = last;
    }
    ImGui::BeginDisabled(last == 0);
    ImGui::SetNextItemWidth(-ImGui::GetStyle().ItemSpacing.x * 2);
    if (text_entry::field("##flickernote", text, kNoteSize, 0, last ? "Note for the last spot" : nullptr) && text[0]) {
        append(last, std::string("note ") + text);
        std::lock_guard<std::mutex> lk(g_mu);
        g_status = "Spot " + std::to_string(last) + " note saved";
        LOG("[flicker] spot %d note: %s", last, text);
    }
    ImGui::EndDisabled();
}
}  // namespace flickerspots

void tab_developer() {
    using namespace switch_settings;
    // (what a player sees is in their language; the options behind the checkbox are for developers, in English)
    const ui_text::MenuTexts& tx = ui_text::menu();
    // updates (update_notice_switch.h): for every player, before the developer options
    heading(tx.updateHeading);
    {
        bool on;
        if (check(lbl(tx.updateCheck, "updatecheck").c_str(), update_notice::check_enabled(), &on))
            update_notice::set_check_enabled(on);
        help(tx.updateCheckHelp);
        const update_notice::Info u = update_notice::info();
        char line[512];
        switch (u.state) {
        case update_notice::State::kNewer:
            snprintf(line, sizeof line, tx.updateNewer, u.latest.c_str(), u.current.c_str());
            warn("%s", line);
            break;
        case update_notice::State::kUpToDate:
            snprintf(line, sizeof line, tx.updateCurrent, u.current.c_str());
            note("%s", line);
            break;
        case update_notice::State::kChecking: note("%s", tx.updateChecking); break;
        case update_notice::State::kFailed:
            snprintf(line, sizeof line, tx.updateFailed, u.detail.c_str());
            note("%s", line);
            break;
        case update_notice::State::kDevBuild: note("%s", tx.updateDevBuild); break;
        case update_notice::State::kOff: note("%s", tx.updateOff); break;
        case update_notice::State::kIdle: break;
        }
    }
    ImGui::Spacing();
    warn("%s", tx.devWarn);
    bool dev;
    if (check(lbl(tx.devShow, "devshow").c_str(), dev_options(), &dev)) set_dev_options(dev);
    help(tx.devShowHelp);
    if (!dev_options()) return;
    devsaves::section();  // (local)
    flickerspots::section();  // (local, 9 Dec 2026)
    heading("Debug server");
    {
        // the saved choice (read at start, debug_switch.cpp), not whether the server runs now
        static int saved = -1;
        if (saved < 0) {
            std::string v;
            saved = hostui::get(kKeyDebugServer, v) && v == "1" ? 1 : 0;
        }
        bool v;
        if (check("Debug server (network)", saved == 1, &v)) {
            saved = v ? 1 : 0;
            hostui::post([v] { hostui::set(kKeyDebugServer, v ? "1" : "0"); });
        }
        help("Development only. From the next start, the game listens on port 6543 of the local network\n"
             "for tools/switch/wwhd_debug.py (logs, files, screenshots, warps, restart), with NO password:\n"
             "anyone on the same network can use it. Leave it off otherwise. See docs/debug-server.md.");
        if (debug_switch::running()) note("Running now on port %d.", debug_switch::port());
        if ((saved == 1) != debug_switch::running()) note("Applies at the next start.");
    }
    heading("Draw optimizations (A/B test)");
    for (int i = 0; i < gfxsw::kDrawOpts; i++) {
        static const char* const names[] = {"Skip unchanged fixed state", "Shadow draws without the pixel shader",
                                            "Cache textures of shared surfaces", "Keep vertex layouts",
                                            "Submit every 1024 draws", "Render profiler (slower)",
                                            "Prefetch shader data", "Skip unchanged target/state registers",
                                            "Skip the TV picture (Off-TV Play)", "Target memo by state words",
                                            "Fixed state in three parts", "Vertex states by layout",
                                            "Vertex copies on a copy thread"};
        static_assert(sizeof names / sizeof names[0] == gfxsw::kDrawOpts, "a name per switch");
        static const char* const what[] = {
            "Skips setting the GPU's fixed state (blend, depth, culling) again when a draw's is the same as the last.",
            "Draws that only write depth (shadow maps) run without a pixel shader.",
            "Texture lookups at addresses shared by several surfaces are remembered instead of searched again.",
            "Each vertex shader keeps its vertex layout instead of building it for every draw.",
            "Hands the GPU a batch of draws every 1024 draws instead of every 256: fewer submits, more latency.",
            "The render thread's profiler: counts commands, draws and register changes and logs a [prof] line.\n"
            "Slower while on; its report is what Save performance report writes.",
            "Reads ahead the shader data a draw is about to use, so the memory is already in the cache.",
            "Render targets, fixed state and viewport are looked up again only when their registers changed.",
            "In Off-TV Play the TV picture nobody sees is not drawn (about 1.8 ms of GPU a frame docked).",
            "Remembers the render target of a draw by the words of its state and skips repeats in the same frame.",
            "Keeps the fixed state in three separate remembered parts instead of one.",
            "Remembers vertex states by the identity of their layout.",
            "A helper thread on core 3 copies the game's vertex data for the GPU while the render thread goes on.",
        };
        static_assert(sizeof what / sizeof what[0] == gfxsw::kDrawOpts, "a text per switch");
        bool on;
        if (i % 2) ImGui::SameLine(0, 30);
        if (check(names[i], gfxsw::draw_opt(i), &on)) gfxsw::set_draw_opt(i, on);
        help(what[i]);
    }
    help("Turn them off and on again in the same spot: the log marks each change with its frame.\n"
         "Not saved: they are on again at the next start.");
    heading("Shaders");
    {
        const int cur = gfxsw::shader_compile_threads();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Shader compile threads");
        for (int n = 0; n <= 3; n++) {
            ImGui::SameLine();
            char label[16];
            snprintf(label, sizeof label, n ? "%d##shthr" : "Auto##shthr", n);
            static const char* const tips[] = {
                "Automatic (default): three threads while the picture waits for its shaders (the option below, the\n"
                "start-up), one otherwise.",
                "One thread compiles the shaders the game is waiting for (how it was before the test).",
                "Two threads, always. In play they take about 3 fps while they run.",
                "Three threads, always. In play they take about 3 fps while they run."};
            if (radio_tip(label, cur == n, tips[n])) gfxsw::set_shader_compile_threads(n);
        }
        help("How many threads compile the shaders the game is waiting for (a new place, an item seen for the\n"
             "first time). Not saved.");
    }
    {
        // (#49) a model seen for the first time: wait for its shaders instead of drawing it piece by piece
        const int cur = shader_wait::mode();
        ImGui::TextUnformatted("Draws of a shader still compiling");
        for (int m = 0; m < shader_wait::kModes; m++) {
            if (m) ImGui::SameLine();
            static const char* const tips[] = {
                "Draws of a shader that is still compiling are skipped (as before): the item or clothes appear piece\n"
                "by piece while the shaders compile.",
                "The picture waits for the shaders (a short freeze, only the first time) while an item is shown: Link\n"
                "holding up an item, opening a chest.",
                "As the previous choice, and also in every cutscene, talk and door.",
                "Always waits for the shaders, everywhere (new places freeze for a moment)."};
            if (radio_tip(shader_wait::label(m), cur == m, tips[m])) {
                shader_wait::set_mode(m);
                hostui::post([m] { hostui::set(kKeyShaderWait, std::to_string(m)); });
            }
        }
        help("Issue #49: what a draw does while its shader compiles. Saved. The log's [shader-wait] lines say how\n"
             "long it waited.");
    }
    heading("Edge smoothing (test)");
    {
        // (issue #58) not saved: on again at the next start (debug server: hudmark)
        bool v;
        if (check("FXAA at the game's HUD start", gfxsw::fxaa_hud_marks(), &v)) gfxsw::set_fxaa_hud_marks(v);
        help("With Edge smoothing (FXAA) on: the picture is smoothed where the game begins drawing its HUD and menus.\n"
             "Off: where the renderer guesses it from the draws (as before), which a fade or a 2D pass before the HUD\n"
             "can start too early. Nothing changes with FXAA off. Not saved: on again at the next start.");
    }
    heading("Performance tests");
    {
        // not saved: off at the next start (debug server: miiverse; shadowscale and noao are in the Picture tab)
        bool stop;
        if (check("Stop the Miiverse thread", hle_olv::parked(), &stop)) hle_olv::set_parked(stop);
        help("Test: the game's Miiverse thread (Tingle Bottle and Miiverse requests, which always fail here) stops\n"
             "instead of running a step every millisecond. Measured: no change in fps or\n"
             "main-thread time in the four Outset views. Not saved: off at the next start.");
    }
    heading("Controller and screen (test)");
    // (Debug: the GamePad view is not offered to players) which Wii U controller the Switch controller is: the game's own control mode must match it (with
    // the Pro Controller chosen here the GamePad lies on the table and sends nothing, system_stubs.cpp)
    {
        // saved as controllerMode. The single screen is fixed at start (switch_settings::apply_at_start): the game's
        // screen mode, its controller picker and its options follow it from the title on (screen_mode.cpp), not in
        // the middle of play. Between the Wii U's own GamePad and Pro Controller the choice applies at once.
        using switch_settings::ControllerMode;
        const bool single = screen_mode::single_screen(), pro = input::pro_controller();
        static int saved = -1;  // the saved choice (ControllerMode)
        if (saved < 0) saved = int(single ? ControllerMode::kSingle : pro ? ControllerMode::kPro : ControllerMode::kGamePad);
        auto choose = [&](ControllerMode m, const char* value) {
            saved = int(m);
            hostui::post([single, m, value] {
                if (!single && m != ControllerMode::kSingle) hostui::set_pro_controller(m == ControllerMode::kPro);
                hostui::set(switch_settings::kKeyControllerMode, value);
            });
        };
        ImGui::TextUnformatted("The controller acts as");
        if (radio_tip("GamePad, single screen", saved == int(ControllerMode::kSingle), "Plays in Off-TV Play from the title screen on: no controller choice, Minus opens the Map.\nTakes effect at the next start.")) choose(ControllerMode::kSingle, "single");
        ImGui::SameLine();
        if (radio_tip("Wii U GamePad", saved == int(ControllerMode::kGamePad), "The game as on the Wii U with the GamePad (TV play, its controller choice). Applies at once\nfrom the Pro Controller choice.")) choose(ControllerMode::kGamePad, "gamepad");
        ImGui::SameLine();
        if (radio_tip("Wii U Pro Controller", saved == int(ControllerMode::kPro), "The game as on the Wii U with the Pro Controller. The GamePad lies on the table and sends nothing.")) choose(ControllerMode::kPro, "pro");
        help("For testing (not offered to players). GamePad, single screen: play in Off-TV Play from the\n"
             "title screen on, no controller choice, Minus the Map. Wii U GamePad and Pro Controller:\n"
             "the game as on the Wii U (TV play, its controller choice); between those two the choice applies\n"
             "at once, to or from the single screen from the next start.");
        if ((saved == int(ControllerMode::kSingle)) != single) note("Applies at the next start.");
        // the GamePad screen (items, map), full size instead of the TV picture
        const bool view = gfxsw::gamepad_view();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("The screen shows");
        ImGui::SameLine();
        if (radio_tip("TV picture", !view, "The window shows the TV picture. ZL + ZR + Minus switches between the two while playing.")) gfxsw::set_gamepad_view(false);
        ImGui::SameLine();
        if (radio_tip("GamePad screen", view, "The window shows the GamePad screen (items, map) full size; the touch screen works as the GamePad's.")) gfxsw::set_gamepad_view(true);
        help("ZL + ZR + Minus switches between them while playing. On the GamePad screen the touch\n"
             "screen works as the GamePad's (items, map). With the Pro Controller chosen above, the GamePad\n"
             "picture is drawn only while it is shown (test: what the game puts there in that mode).");
        bool pip = false;
        if (check("GamePad screen in a corner of the TV picture", gfxsw::gamepad_pip(), &pip, !pro))
            hostui::post([pip] { switch_settings::set_gamepad_pip(pip); });
        help("While the TV picture is shown, the GamePad's (items, map) also appears small in the\n"
             "bottom right corner, and the touch screen works inside it. Only with the GamePad chosen above.");
    }
    heading("Diagnostics");
    // the clocks, asked at most once a second (clkrst)
    static double clocks_t = -10;
    static std::string clocks;
    if (now_s() - clocks_t >= 1.0) {
        clocks_t = now_s();
        clocks = gfxsw::clock_report_now();
    }
    if (!clocks.empty()) note("Now: %s (%s).", clocks.c_str(), gpu_profile_status().c_str());
    {
        bool v;
        if (check("Log the main thread's runtime calls", threads::main_sampler(), &v)) {
            threads::set_main_sampler(v);
            hostui::post([v] { hostui::set(kKeyMainSampler, v ? "1" : "0"); });
        }
        help("Every 5 s the log says where the game's main thread spends its time in the runtime ([main] lines).\n"
             "Saved: it also starts with the game when on.");
        ImGui::SameLine(0, 30);
        if (check("Log the game threads' CPU use", threads::sched_stats(), &v)) threads::set_sched_stats(v);
        help("Every 5 s the log says each game thread's share of its core ([sched] lines).\n"
             "Not saved: off at the next start.");
    }
    {
        bool v;
        if (check("Capture a frame with both sticks clicked", switch_settings::capture_combo(), &v))
            hostui::post([v] { switch_settings::set_capture_combo(v); });
        help("Writes the next frame's pictures to sdmc:/switch/wwhd/captures for a picture that\n"
             "goes wrong; the game freezes for a few seconds meanwhile. Off: no accidental captures.");
    }
    {
        // the render profiler's latest report (render_prof.h; on with "Render profiler" above) to the SD card,
        // with the build and settings header the desktop's "Copy performance report" puts on the clipboard
        static std::string saved;
        static double savedAt = -10;
        if (ImGui::Button("Save performance report")) {
            const std::string report = rprof::latest_report();
            reporthdr::Info h;
            h.version = build::version();
            h.commit = build::commit();
            h.os = reporthdr::os_description();
            h.gpu = "Tegra X1";
            h.renderer = "deko3d";
            h.host = "Switch";
            h.fps = interp::mode() == 2 ? "true 60 fps" : interp::mode() == 1 ? "60 fps interpolation" : "30 fps";
            h.scale = hostui::res_scale();
            if (const int g = motion::settings().source; g != motion::kOff) h.gyro = motion::source_id(g);
            const std::string text = reporthdr::format(h) +
                (report.empty() ? std::string("No report: turn on \"Render profiler (slower)\" above, play a few "
                                              "seconds in the spot to measure, then save again.\n")
                                : report);
            const time_t now = time(nullptr);
            struct tm t;
            localtime_r(&now, &t);
            char path[96];
            snprintf(path, sizeof path, "logs/perf_%04d-%02d-%02d_%02d-%02d-%02d.txt", t.tm_year + 1900, t.tm_mon + 1,
                     t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
            if (FILE* f = fopen(path, "w")) {
                fwrite(text.data(), 1, text.size(), f);
                fclose(f);
                saved = std::string("sdmc:/switch/wwhd/") + path;
                LOG("[perf] performance report saved to %s%s", saved.c_str(), report.empty() ? " (no report yet)" : "");
            } else {
                saved = "could not write logs/";
            }
            savedAt = ImGui::GetTime();
        }
        if (ImGui::GetTime() - savedAt < 4.0) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", saved.c_str());
        }
        help("Where the renderer spends its time over the last few seconds, as text for a bug report:\n"
             "turn on \"Render profiler (slower)\", play in the spot, then save. File in sdmc:/switch/wwhd/logs/.");
    }
}

bool load_font(ImGuiIO& io) {
    // the console's own font (shared font service), kept by the system: the atlas does not own it
    if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
        PlFontData font;
        if (R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard))) {
            ImFontConfig cfg;
            cfg.FontDataOwnedByAtlas = false;
            if (io.Fonts->AddFontFromMemoryTTF(font.address, int(font.size), 17.0f, &cfg)) {
                LOG("[overlay] font: the system's shared font");
                return true;
            }
        }
    }
    return false;
}

bool frame_layer_wanted(std::string& toast) {
    if (!prepare_graphics::screen_line().empty()) toast = prepare_graphics::screen_line();
    const bool screen = prepare_graphics::running() || background_shaders::card().up;
    // (this fork) a new release shows only in the menu (Dev tab > Updates), never over the game
    return screen;
}
void frame_layer_draw(float w, float h) {
    if (!background_shaders::draw_screen(w, h)) prepare_graphics::draw_screen(w, h);
}

bool screen_swap_allowed() { return dev_options() || !screen_mode::single_screen(); }

void register_ext() {
    namespace ext = overlay::ext;
    menu_i18n::set_language_source(ui_text::language_code);  // upstream's menu texts in the game's language (menu_i18n.h)
    // the Switch renderer has its own options (Switch tab); one screen, and the controller maps by position
    // Saves, Picture, Controls, Audio, Mods, Changes, Warp, Dev (its content only with "Show developer options"),
    // Language / About
    ext::add_tab({"picture", "Video", tab_picture, nullptr}, "audio");  // (local) shown as "Video"; its id stays "picture"
    ext::add_tab({"controller", "Controls", tab_controller, nullptr}, "audio");
    ext::add_tab({"warp", "Warp", tab_warp, nullptr});
    ext::add_tab({"changes", "Changes", changes_tab::draw, nullptr}, "warp");  // (this fork) right after Mods
    ext::add_tab({"developer", "Dev", tab_developer, nullptr});
    // Shortcuts: keyboard keys and desktop actions (full screen, screenshot); the controller column is unbound but for Home
    for (const char* id : {"graphics", "display", "controls", "shortcuts"}) ext::hide_tab(id);
    ext::Features f;
    f.clipboard = false;    // the paths are shown instead
    f.file_picker = false;
    f.screenshots = false;  // the console's own capture button
    f.full_states = false;  // portable states only (savestate.cpp)
    f.code_mods = false;       // the code mods built into the NRO instead (guest_builtin_ui.h)
    f.mod_downloads = false;   // no catalogue or Story Notebook download: mods from the mods folder
    f.speaker_choice = false;  // audout plays stereo
    f.keyboard = false;        // a controller only
    ext::set_features(f);
    ext::set_font_loader(load_font);
    // ZL + ZR held, Minus: the window switches between the TV and the GamePad picture (not the menu); only with
    // developer options shown or a controller choice other than the single screen (screen_swap_allowed)
    ext::add_shortcut([](const overlay::PadValues& pad, bool menu_open) {
        static bool latched = false;
        const bool combo = screen_swap_allowed() && pad[input_map::kPadLT] > 0.5f && pad[input_map::kPadRT] > 0.5f &&
                           pad[input_map::kPadOptions] > 0.5f;
        if (!combo || menu_open) {
            latched = latched && combo;
            return false;
        }
        if (!latched) {
            LOG("[screen] ZL + ZR + Minus: the picture switches (developer options %d, single screen %d)", int(dev_options()),
                int(screen_mode::single_screen()));
            gfxsw::set_gamepad_view(!gfxsw::gamepad_view());
        }
        latched = true;
        return true;
    });
    // the system keyboard for the overlay's text fields (no physical keyboard)
    ext::set_text_input([](const text_entry::Request& r, text_entry::Done done) {
        input::prompt_text(r.initial, r.max_len, std::move(done));
    });
    // Prepare graphics and the first start's card cover the game while the menu is closed
    ext::add_frame_layer({frame_layer_wanted, [](float w, float h) {
                              frame_layer_draw(w, h);
                              return true;
                          }});
    // (this fork) the boost ring and the climb wheel (mod_hud_switch.cpp): only on frames where one is visible
    ext::add_frame_layer({[](std::string&) { return mod_hud::wanted(); }, [](float w, float h) {
                              mod_hud::draw(w, h);
                              return false;
                          }});
}
}  // namespace overlay_switch
