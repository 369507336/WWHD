// Switch-only settings: the handheld GPU profile (apm) and the picture and counter options the
// settings overlay's Switch tab changes, saved in settings.ini (settings_ini.h; the variables these stand for,
// such as WWHD_CPU_CLOCK, are ignored in its [dev] section).
#pragma once
#include <string>

namespace switch_settings {

// Handheld GPU profiles (apm's official configurations; docked is left to the system). The game always runs at
// kGpuFixed; the others only for tests (WWHD_TEST_GPU_PROFILE in [dev], perf_test.py gpu-profile).
// No clock is set through clkrst any more (the CPU steps and GPU 614 MHz were removed 2026-10-13: a CPU clock
// set that way kept an Erista console from waking from sleep, #33); overclocks are sys-clk's job.
enum GpuProfile : int { kGpuStock, kGpu384, kGpu460, kGpu460Mem1600, kGpuProfiles };
constexpr int kGpuFixed = kGpu384;  // every player's (Nintendo's 384 MHz handheld profile; not a menu choice)
int gpu_profile();                // the one in use
// apm's handheld configuration in use ("" before the first change); its id for the log and the menu
std::string gpu_profile_status();

// Picture profiles, one per mode (as SwitchWaker's [handheld]/[docked] options): the 3D scene's resolution and
// dynamic resolution. The active mode's profile applies by itself on dock / undock. Defaults: handheld 720p
// (1280x720), docked 1080p (1920x1080), dynamic resolution on in both.
enum Mode : int { kHandheld, kDocked, kModes };
const char* mode_label(int m);    // "Handheld" / "Docked"
int active_mode();
struct ResProfile {
    float scale = 1.0f;
    bool dynamic = true;
};
ResProfile res_profile(int m);
void set_res_profile(int m, ResProfile p);  // saves it; applies it now when m is the active mode
// (local, resolution by name) the 3D scene's resolutions the menu offers: 720p, 900p, 1080p (factors of the game's
// 1280x720). The picture on screen stays 1920x1080 at each. res_level: the level a factor counts as, rounded up
// (a saved 0.75 is 720p), anything above 1.5 is 1080p
constexpr int kResLevels = 3;
constexpr float kResLevelScales[kResLevels] = {1.0f, 1.25f, 1.5f};
constexpr const char* kResLevelNames[kResLevels] = {"720p", "900p", "1080p"};
inline int res_level(float scale) {
    for (int i = 0; i < kResLevels; i++)
        if (scale <= kResLevelScales[i] + 0.01f) return i;
    return kResLevels - 1;
}
inline float res_level_scale(float scale) { return kResLevelScales[res_level(scale)]; }

// host loop, often: once a second, the active mode's picture profile (dock / undock)
void tick();

// at start (main.cpp): the GPU profile, then the saved picture and counter options
void apply_at_start();

// settings.ini keys of the Switch tab
constexpr const char* kKeyGpuProfile = "switchGpuProfile";  // written by older menus; reset to "384" at start
constexpr const char* kKeyCpuClock = "switchCpuClock";  // removed option: only read to log that it is ignored
constexpr const char* kKeyExposure = "switchExposure";
constexpr const char* kKeyContrast = "switchContrast";
constexpr const char* kKeySaturation = "switchSaturation";
constexpr const char* kKeyGamma = "switchGamma";
constexpr const char* kKeyVibrance = "switchVibrance";  // (local, 2026-12-07) 0..1, 0 (off) by default
constexpr const char* kKeyFpsCounter = "switchFpsCounter";
constexpr const char* kKeyCaptureCombo = "switchCaptureCombo";
constexpr const char* kKeyShadowScale = "switchShadowScale";  // shadow map scale: "0.5" (Fast), "1" (Original, the default), "2" (High)
constexpr const char* kKeyAmbientOcclusion = "switchAmbientOcclusion";  // "1" on (the default), "0" off (gfxsw::skip_ao)
constexpr const char* kKeyAnisoLevel = "switchAnisoLevel";  // anisotropic filtering: 1 (off, the default), 2, 4, 8, 16
constexpr const char* kKeyAniso = "switchAniso";  // the old on/off key: read only when switchAnisoLevel is absent ("1" = 16x), never written
constexpr const char* kKeyFxaa = "switchFxaa";                   // gfxsw::fxaa (issue #21), off by default
constexpr const char* kKeyNightMode = "switchNightMode";  // (local) Night mode on ("1") or off (gfxsw::night_mode)
constexpr const char* kKeyNightStrength = "switchNightStrength";  // (local) its strength in percent, 10..100
constexpr const char* kKeySharpen = "switchSharpen";  // (local, item 7) sharpening before the HUD: 0 off (the default) to 3 High
constexpr const char* kKeyUpscaler = "switchUpscaler";  // (local, item 7 phase 2) the scale-up below 1080p: 0 Stretch, 1 FSR 1, 2 SGSR (the default)
constexpr const char* kKeyBloom = "switchBloom";                 // gfxsw::bloom
constexpr const char* kKeyHd2d = "switchHd2d";  // (hd-textures) HD 2D art "0" off (the default), "2" or "4" (gfxsw::hd2d)
constexpr const char* kKeyHd2d3d = "switchHd2d3d";  // (v0.5.0 trial) HD world textures "0" off (the default), "2" or "4" (gfxsw::hd2d_3d)
constexpr const char* kKeyDistanceBlur = "switchDistanceBlur";  // gfxsw::distance_blur
// which Wii U controller the Switch controller is (Debug section): single (the GamePad, single screen; the default),
// gamepad, pro; single <-> the others from the next start (screen_mode::single_screen)
enum class ControllerMode : int { kSingle, kGamePad, kPro };
constexpr const char* kKeyControllerMode = "controllerMode";
constexpr const char* kKeyGamepadPip = "switchGamepadPip";  // the GamePad picture in a corner (gfxsw::gamepad_pip)
// Debug: the network debug server (debug_switch.h) and the main thread's runtime-call sampler (threads.cpp),
// both off by default and read at the next start, before anything else (main.cpp)
constexpr const char* kKeyDebugServer = "switchDebugServer";
constexpr const char* kKeyDevSaves = "switchDevSaves";  // (local) the Dev tab's "Dev saves" list shown ("1") or folded ("0")
constexpr const char* kKeyDevOptions = "switchDevOptions";  // "Show developer options" (Dev tab): the Dev tab; off by default
constexpr const char* kKeyMainSampler = "switchMainSampler";
// Debug: draws wait for their shaders (shader_wait_switch.h, #49): 0 off (the default) .. 3 always
constexpr const char* kKeyShaderWait = "switchShaderWait";
// (local) the Switch tab's frame rate: "30", "40", "60", "120" (frame interpolation at that rate; 30 off; a saved "240" is read as 120) or
// "true60"; applied at start unless WWHD_INTERP, WWHD_INTERP_FPS or WWHD_TRUE60 is set
constexpr const char* kKeyFrameRate = "switchFrameRate";
// per mode: <key>.handheld / <key>.docked
constexpr const char* kKeyResScale = "switchResScale";
constexpr const char* kKeyDynamicRes = "switchDynamicRes";
// the saved anisotropic level: switchAnisoLevel, else the old switchAniso ("1" meant 16x, "0" off), else 1 (off)
int saved_aniso_level();
const char* aniso_level_setting(int level);  // "1", "2", "4", "8" or "16": what switchAnisoLevel holds
void save_picture();       // the current picture adjustments into settings.ini
// debug: both sticks clicked capture the next frame (PNGs on the SD card, a few seconds' freeze); off by
// default so it cannot happen by accident (Switch tab; saved)
bool capture_combo();
void set_capture_combo(bool on);  // saves it
// the GamePad picture in a corner of the TV picture (gfxsw::gamepad_pip); off by default
void set_gamepad_pip(bool on);    // saves it

}  // namespace switch_settings
