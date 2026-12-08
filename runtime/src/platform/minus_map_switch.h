// (this fork) A tap of Minus opens the in-game menu on its MAP tab (the sea chart, or the dungeon map in a dungeon);
// Plus stays the item menu. The tap reaches the game as Plus after Minus is let go (input_switch.cpp); this sets
// the menu's next tab (hdIngameUi_c +0x228, MAP = 1, as story_chart.cpp's open_in_list) for that opening only and
// puts the game's value back when the menu closes. Single screen with the controller as the GamePad only.
// Also (2026-12-03) ZL and ZR in the open menu: the previous and the next tab (Items, MAP, Bottles, wrapping round);
// the game has no use for them there (its menu input registers nothing for them).
#pragma once

#include <string>

struct Cpu;

namespace minus_map {
void request();  // host loop (input::update): a Minus tap was sent as Plus
void tab_request(int step);  // host loop: ZL (-1) or ZR (+1) pressed; acted on only while the menu is open
bool bottles_tab_hidden();   // (9 Dec 2026) the Bottles tab hidden ([dev] WWHD_BOTTLES_TAB=1 shows it)

void frame(Cpu* c);
std::string map_state();  // (read-only, debug "mapstate") the UI, MAP screen, sea chart and dungeon map states  // game thread, at the frame boundary (interp.cpp, after ss::service)
}  // namespace minus_map
