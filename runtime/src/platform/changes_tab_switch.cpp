// (this fork, 2026-12-06) The Changes tab (changes_tab_switch.h): what this port does differently from the original game.
// Each line: a name, one line of description, the state, and whose it is. Two kinds of line:
//  - port defaults (the port changes the game out of the box): always listed; "port default" while as shipped, "your
//    setting" when the player changed it (switched back to the game's own: "Off, your setting")
//  - the player's own settings (mods, picture options, the frame rate...): listed only when they differ from the game
// Bug fixes are left out. HD 2D art joins the Picture group when the hd-textures branch is merged.
// Every text goes through menu_i18n::tr (rows in menu_i18n_changes.inc; mod names and descriptions in menu_i18n_mods.inc).
#include "changes_tab_switch.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "imgui.h"
#include "controller_lost_switch.h"
#include "minus_map_switch.h"
#include "mod_hud_switch.h"
#include "settings_switch.h"
#include "../gfx/switch_renderer.h"
#include "../input.h"
#include "../input_map.h"
#include "../interp.h"
#include "../menu_i18n.h"
#include "../mods/fast_forward.h"
#include "../mods/manager.h"
#include "../mods/mods.h"
#include "../screen_mode.h"

namespace changes_tab {
namespace {
using menu_i18n::tr;
const char* const kGroupNames[kGroups] = {"Gameplay", "Camera", "Picture", "Controls and screens"};

std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char b[160];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}
// a factor as "1.5x" (no trailing zeros: 2x, 1.25x)
std::string times(float f) { return fmt("%.3gx", double(f)); }
// a mod's description (translated) up to the end of its first sentence
std::string first_sentence(const char* text) {
    std::string_view s(text);
    for (size_t i = 0; i + 1 < s.size(); i++)
        if (s[i] == '.' && s[i + 1] == ' ') return std::string(s.substr(0, i + 1));
    return std::string(s);
}
bool same(float a, float b) { return std::fabs(a - b) < 0.005f; }

// the value a mod that is on shows: its main setting, else "On"
std::string mod_value(std::string_view id) {
    auto traversal = [](std::string_view key) {
        for (const auto& o : mods::manager::traversal_options())
            if (key == o.profile_key) return times(o.value());
        return std::string(tr("On"));
    };
    if (id == "camera-distance") {
        std::string v = times(mods::camera_distance_factor());
        if (!same(mods::camera_distance_sail_factor(), 1.0f))
            v += ", " + fmt(tr("sailing %s"), times(mods::camera_distance_sail_factor()).c_str());
        if (mods::camera_distance_min() > 0.0f)  // (2026-12-08)
            v += ", " + fmt(tr("at least %.0f"), double(mods::camera_distance_min()));
        return v;
    }
    if (id == "direct-camera")
        return same(mods::camera_speed(), 1.0f) ? tr("On") : fmt(tr("speed %s"), times(mods::camera_speed()).c_str());
    if (id == "lock-on") return fmt(tr("range %s"), times(mods::lock_on_range()).c_str());
    if (id == "dropped-items-stay")
        return fmt(tr("%d s, at most %d"), mods::dropped_items_seconds(), mods::dropped_items_cap());
    if (id == "quick-doors") return times(float(mods::quick_doors_speed()));
    if (id == "fast-scenes") return times(float(mods::fast_scenes_speed()));
    if (id == "fast-forward") return times(float(mods::fast_forward_rate()));
    if (id == "quick-use")
        return same(mods::quick_use_speed(), 1.0f) ? tr("On") : fmt(tr("wind-up %s"), times(mods::quick_use_speed()).c_str());
    if (id == "move-speed")
        return fmt(tr("running %s, swimming %s"), times(mods::move_speed_land_factor()).c_str(),
                   times(mods::move_speed_swim_factor()).c_str());
    if (id == "sail-speed")
        return fmt(tr("sail %s, Swift Sail %s"), times(mods::sail_speed_normal_factor()).c_str(),
                   times(mods::sail_speed_swift_factor()).c_str());
    if (id == "ladder-speed") return traversal("ladder-speed.factor");
    if (id == "sidle-speed") return traversal("sidle-speed.factor");
    if (id == "ivy-speed") return traversal("ivy-speed.factor");
    if (id == "hang-speed") return traversal("hang-speed.factor");
    return tr("On");
}

// one mode's resolution: "1080p" or "1080p, dynamic"
std::string res_text(const switch_settings::ResProfile& p) {
    const char* name = switch_settings::kResLevelNames[switch_settings::res_level(p.scale)];
    return p.dynamic ? fmt(tr("%s, dynamic"), name) : std::string(name);
}

bool buttons_changed() {
    const input_map::Mapping m = input_map::current(), d = input_map::Mapping::defaults();
    if (m.pad != d.pad) return true;
    for (const auto& c : m.controllers)
        if (c.pad != d.pad) return true;
    return false;
}

void add(std::vector<Line>& out, Group g, const char* name, std::string description, std::string value, bool yours) {
    out.push_back({g, name, std::move(description), std::move(value), yours});
}
const char* on_off(bool on) { return on ? tr("On") : tr("Off"); }

const ImVec4 kHeading(0.55f, 0.95f, 0.85f, 1.0f), kMuted(0.70f, 0.78f, 0.84f, 1.0f), kYours(1.0f, 0.80f, 0.35f, 1.0f),
    kPort(0.60f, 0.85f, 0.70f, 1.0f);
}  // namespace

std::vector<Line> lines() {
    std::vector<Line> out;
    out.reserve(40);
    using namespace mods;

    // ---- Gameplay (and the Camera group's mods, by their catalogue category)
    {
        const FinishingPause p = finishing_pause();
        add(out, kGameplay, tr("Finishing blow pause"), tr("The game's 200 ms freeze when a blow defeats an enemy."),
            tr(p == FinishingPause::kOff ? "Off" : p == FinishingPause::kShort ? "Short" : "Original"), p != FinishingPause::kOff);
    }
    add(out, kGameplay, tr("Switch wording"), tr("Messages about the Wii U GamePad and Miiverse describe the Switch instead."),
        on_off(port_wording()), !port_wording());
    for (const auto& e : manager::entries()) {
        const std::string_view id = e.id;
        const Group g = id == "soft-chest-light" ? kPicture  // (2026-12-09) a picture change
                        : std::strcmp(e.category, "Camera") == 0 ? kCamera : kGameplay;
        if (id == "finishing-blow-pause" || id == "port-wording") continue;  // above
        if (id == "target-letterbox") {
            // on is the game's own (bars while targeting): listed only when off
            if (!e.enabled())
                add(out, g, tr(e.name), tr("The game shows letterbox bars while targeting; here it does not."), tr("Off"), true);
            continue;
        }
        // a mod that is on (a port default if it ships on); one that ships on and was switched off
        if (e.enabled()) add(out, g, tr(e.name), first_sentence(tr(e.description)), mod_value(id), !e.default_enabled);
        else if (e.default_enabled) add(out, g, tr(e.name), first_sentence(tr(e.description)), tr("Off"), true);
    }

    // ---- Picture
    {
        const int m = interp::mode();
        if (m == 1)
            add(out, kPicture, tr("Frame rate"), tr("The game runs at 30 fps; frame interpolation adds frames in between."),
                fmt("%d fps", interp::fps()), true);
        else if (m == 2)
            add(out, kPicture, tr("Frame rate"), tr("The game's logic runs at 60 steps a second (experimental)."), "True 60", true);
    }
#ifdef __SWITCH2__
    add(out, kPicture, tr("Docked 90 fps"), tr("Docked, 120 fps steps down to 90 instead of 60."),
        on_off(interp::docked_vrr_mode() != 0), interp::docked_vrr_mode() == 0);
#endif
    {
        // (v0.5.0) the shadow fence in every stage; [dev] WWHD_SHADOW_RSYNC or debug "rsync" change it
        const int r = shadow_debug::rsync(-1);
        add(out, kPicture, tr("Shadow and light sync"),
            tr("Shadows and lights are drawn with the frame they belong to, so they no longer flicker. Docked at 120 fps, "
               "the heaviest rooms can drop from 90 to 60 fps."),
            r == 2 ? tr("Some rooms") : on_off(r != 0), r != 1);
    }
    {
        using namespace switch_settings;
        const ResProfile h = res_profile(kHandheld), d = res_profile(kDocked);
        const bool port = same(h.scale, 1.5f) && same(d.scale, 1.5f) && h.dynamic && d.dynamic;
        const std::string v = res_level(h.scale) == res_level(d.scale) && h.dynamic == d.dynamic
                                  ? res_text(h)
                                  : fmt(tr("handheld %s; docked %s"), res_text(h).c_str(), res_text(d).c_str());
        add(out, kPicture, tr("Resolution"),
            tr("The 3D scene's size (the game's own is 720p). Dynamic resolution lowers it a little in busy scenes."), v, !port);
    }
    {
        const int u = gfxsw::upscaler();
        add(out, kPicture, tr("Upscaler"), tr("How the 3D scene is scaled up to the 1080p picture."),
            u == 2 ? "SGSR" : u == 1 ? "FSR 1" : tr("Stretch"), u != 2);
    }
    if (const int s = gfxsw::sharpen_level(); s > 0)
        add(out, kPicture, tr("Sharpening"), tr("Sharpens the 3D scene before the HUD is drawn."),
            tr(s == 1 ? "Low" : s == 2 ? "Medium" : "High"), true);
    if (gfxsw::fxaa()) add(out, kPicture, "FXAA", tr("Smooths jagged edges."), tr("On"), true);
    if (const int a = gfxsw::aniso_level(); a > 1)
        add(out, kPicture, tr("Anisotropic filtering"), tr("Sharper textures seen at an angle."), fmt("%dx", a), true);
    if (const float s = gfxsw::shadow_scale(); !same(s, 1.0f))
        add(out, kPicture, tr("Shadow map size"), tr("The size of the shadows' maps."), tr(s < 1 ? "Fast (half)" : "High (double)"),
            true);
    if (gfxsw::skip_ao()) add(out, kPicture, tr("Ambient occlusion"), tr("The soft shading where surfaces meet."), tr("Off"), true);
    if (!gfxsw::bloom()) add(out, kPicture, tr("Bloom"), tr("The glow around bright light."), tr("Off"), true);
    if (!gfxsw::distance_blur()) add(out, kPicture, tr("Distance blur"), tr("The blur of faraway scenery."), tr("Off"), true);
    if (gfxsw::night_mode())
        add(out, kPicture, tr("Night mode"), tr("A warmer picture with less blue light."), fmt(tr("On, %d%%"), gfxsw::night_strength()),
            true);
    {
        const gfxsw::PictureGrade g = gfxsw::picture_grade_now();
        const bool original = same(g.exposure, 1) && same(g.contrast, 1) && same(g.saturation, 1) && same(g.gamma, 1);
        if (!original) {
            const bool vivid = same(g.exposure, 0.85f) && same(g.contrast, 1.3f) && same(g.saturation, 1.1f) && same(g.gamma, 1);
            add(out, kPicture, tr("Picture adjustments"), tr("Exposure, contrast, saturation and gamma."),
                vivid ? std::string(tr("Vivid"))
                      : fmt(tr("exposure %.2f, contrast %.2f, saturation %.2f, gamma %.2f"), double(g.exposure),
                            double(g.contrast), double(g.saturation), double(g.gamma)),
                true);
        }
        // (local, 2026-12-07) vibrance: its own line, only when on
        if (g.vibrance > 0.004f)
            add(out, kPicture, tr("Vibrance"), tr("Muted colours made more vivid; strong colours nearly unchanged."),
                fmt("%d%%", int(g.vibrance * 100.0f + 0.5f)), true);
    }
    // (hd-textures) HD 2D art: off is the game's own pictures, so the line shows only when a pack is in use
    if (const int hd = gfxsw::hd2d(); hd)
        add(out, kPicture, tr("HD 2D art"), tr("Sharper HUD, menus, map and text, upscaled from the game's own pictures."),
            fmt("%dx", hd), true);
    // (v0.5.0 trial) HD world textures: the same, for the 3D world's textures
    if (const int hd3 = gfxsw::hd2d_3d(); hd3)
        add(out, kPicture, tr("HD world textures (trial)"),
            tr("Sharper ground, buildings, characters and props, upscaled from the game's own textures."), fmt("%dx", hd3),
            true);

    // ---- Controls and screens
    const bool single = screen_mode::single_screen(), gamepad = single && !input::pro_controller();
    add(out, kControls, tr("One screen"), tr("The GamePad's item menu, map and bottles open over the game, on one screen."),
        on_off(single), !single);
    add(out, kControls, tr("Stamina and climb wheels"), tr("The boost ring and the climb wheel are drawn on the main screen."),
        tr(mod_hud::place() == mod_hud::kBesideLink  ? "Beside Link"
           : mod_hud::place() == mod_hud::kAboveHead ? "Above Link's head"
                                                     : "Beside the magic meter"),
        mod_hud::place() != mod_hud::kBesideMagic);
    add(out, kControls, tr("Controller-lost pause"),
        tr("With no controller connected, the game pauses and the system's controller screen opens."),
        on_off(controller_lost::pause_on()), !controller_lost::pause_on());
    add(out, kControls, tr("Minus opens the map"), tr("A tap of Minus opens the item menu on its map; + always opens it on Items."),
        on_off(gamepad), !gamepad);
    add(out, kControls, tr("ZL / ZR change tabs"), tr("In the item menu, ZL and ZR move to the previous and next tab."),
        on_off(gamepad), !gamepad);
    if (minus_map::bottles_tab_hidden())  // (9 Dec 2026)
        add(out, kControls, tr("Bottles tab hidden"),
            tr("The item menu has no Bottles tab: the bottles it listed came from Miiverse, which no longer exists."),
            tr("On"), false);
    add(out, kControls, tr("File select"), tr("B returns to the title screen; no Quit button."), tr("On"), false);
    add(out, kControls, tr("Shortcuts"), tr("+ in this menu: restart or quit the game, and Night mode."), tr("On"), false);
    add(out, kControls, tr("Quit with + and Minus"), tr("Hold + and Minus together for 2 seconds to quit the game."), tr("On"),
        false);
    add(out, kControls, tr("Menu peek"), tr("Hold L + R + ZL + ZR in this menu to see the game behind it."), tr("On"), false);
    if (buttons_changed())
        add(out, kControls, tr("Button mapping"), tr("Buttons moved from their usual places."), tr("Changed"), true);
    return out;
}

void draw() {
    const std::vector<Line> all = lines();
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", tr("Everything this port does differently from the original game. Port defaults are always listed; "
                                "your own settings only when they differ from the game. Bug fixes are not listed."));
    ImGui::PopStyleColor();
    for (int g = 0; g < kGroups; g++) {
        bool any = false;
        for (const Line& l : all) any |= l.group == g;
        if (!any) continue;
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, kHeading);
        ImGui::SeparatorText(tr(kGroupNames[g]));
        ImGui::PopStyleColor();
        char table_id[16];
        snprintf(table_id, sizeof table_id, "changes%d", g);
        if (!ImGui::BeginTable(table_id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX))
            continue;
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 12.0f);
        int n = 0;
        for (const Line& l : all) {
            if (l.group != g) continue;
            ImGui::PushID(n++);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            // a selectable name: the controller's focus moves line by line, and the page scrolls with it (nothing happens on A)
            ImGui::Selectable(l.name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns);
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextWrapped("%s", l.description.c_str());
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", l.value.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, l.yours ? kYours : kPort);
            ImGui::TextWrapped("%s", tr(l.yours ? "your setting" : "port default"));
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, ImGui::GetTextLineHeightWithSpacing()));  // room under the last line
}
}  // namespace changes_tab
