// (this fork, 2026-12-06) The WWHD menu's Changes tab: a read-only list of everything that differs from the original
// game, grouped Gameplay / Camera / Picture / Controls and screens (changes_tab_switch.cpp). Port defaults are always
// listed, marked "port default" (or "your setting" when the player switched one back); the player's own settings only
// when they differ from the game. Bug fixes are not listed.
#pragma once

#include <string>
#include <vector>

namespace changes_tab {
enum Group : int { kGameplay, kCamera, kPicture, kControls, kGroups };
struct Line {
    Group group;
    std::string name, description, value;
    bool yours = false;  // the player's setting (else the port's default)
};
std::vector<Line> lines();  // render thread: the list as it stands now
void draw();                // the tab's page (overlay_switch.cpp registers it after Mods)
}  // namespace changes_tab
