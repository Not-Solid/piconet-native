#pragma once

#include <cstdint>

// Variable refresh rate (G-SYNC / FreeSync / Adaptive-Sync): the presents set the screen's refresh timing.
// Presentation only: which present mode the surface has and when presents go out; nothing the game reads.
//
// Who says when: AURORA_VRR=0|1 in the environment at the start is the host's own VRR setting (the native program's Options >
// DISPLAY > VRR); on or off while running (AuroraPictureSettings.vrr). Without AURORA_VRR nothing here is used.
//
// What can be known, and from where (Windows; elsewhere why_not() is NoDisplay):
//   - Tearing presents (DXGI_FEATURE_PRESENT_ALLOW_TEARING, IDXGIFactory5): Windows and the driver allow presents that do not wait
//     for the refresh in a window. Needed for the present mode that lets a variable refresh follow the presents (Immediate: sync
//     interval 0 with the tearing flag on a flip-model swap chain, Dawn's Direct3D 12 surface).
//   - The display's range, from its EDID as Windows keeps it (the registry's copy, the one Windows itself read): the FreeSync range of
//     AMD's vendor block, HDMI's VRR range (HDMI Forum block), or a continuous-frequency display's range limits when they span 2x or
//     more. The top of the range is the mode's refresh rate now (QueryDisplayConfig), the bottom the EDID's.
//   - The window covers its whole screen (borderless fullscreen): the compositor can then hand its presents straight to the screen.
//   - NOT known: whether the driver's G-SYNC / FreeSync switch is on. No Windows or DXGI call says so (only the vendors' own
//     libraries do). So it is measured: the screen's refreshes (IDXGIOutput::WaitForVBlank, a thread of its own) are counted against
//     the presents made; refreshes following the presents (and not the mode's rate) is VRR seen active. The measure needs presents
//     between the range's bottom and 3% under the mode's rate, which the cap below always gives.
//
// At the screen's own refresh, no VRR: when the host's pictures a second fill the screen's refresh (set_picture_rate: 240 pictures on a
// 240 Hz screen, high refresh's real 240), VRR is not put in use: presents a hair early at the range's very top would tear, and at
// the top VRR has nothing to even out. The surface keeps its own present mode and the pace its fixed-refresh grid, exactly as with the
// setting off. VRR is in use when the pictures are fewer than the refreshes (the game's own 60 a second, high refresh's 180 on a
// 200 Hz screen), never while the CRT beam simulator is wanted (hold_off: it needs the screen's fixed refresh).
//
// The cap: presents stay at or under cap_hz() = max - max*max/3600 (the margin the drivers' own low-latency caps use: 224 of 240,
// 189 of 200, 138 of 144), so that each present comes after the screen is ready again and none tears. The host paces to it (the
// native program: pictures a second = the largest whole multiple of the game's 59.94 under the cap).
//
// Tests: AURORA_VRR_TEST_RANGE=<min>-<max> the window's display taken as one with that range at <max> Hz, tearing presents allowed and
// the window as covering it (a hidden window's run); AURORA_VRR_ASSUME_ACTIVE=1 VRR taken as seen active, nothing measured (a hidden
// window, or a screen where the measure is wrong); AURORA_VRR_PRESENT=fifo the presents queue to the refreshes while VRR is in use
// (sync interval 1: a driver's VRR follows those too, and they wait instead of tearing at the range's top).
namespace aurora::screen::vrr {
enum Why : int {
  Usable = 0,
  NoRange = -1,       // the window's display reports no VRR range
  NoTearing = -2,     // Windows or the driver does not allow tearing presents (or the surface has no Immediate mode)
  NotHost = -3,       // no AURORA_VRR at the start: not the host's to say
  NotWholeScreen = -4,  // the window does not cover its screen
  NoDisplay = -5,     // the window's display not found (or this is not Windows)
};
struct Display {
  bool found = false;
  bool tearing = false;      // DXGI_FEATURE_PRESENT_ALLOW_TEARING
  bool whole = false;        // the window covers the display
  double mode_hz = 0;        // the mode's refresh rate now
  double min_hz = 0, max_hz = 0;  // the VRR range (0, 0: none reported); max_hz is at most mode_hz
  char name[32] = "";        // \\.\DISPLAY1
  char monitor[16] = "";     // the EDID's product name
  char source[40] = "";      // where the range is from
};

// Before the first frame, on Aurora's thread, the surface's present modes known: reads the window's display and says what it found.
void start(bool immediateOffered) noexcept;
void shutdown() noexcept;
bool host() noexcept;
// The host's setting (any thread). in_use(): asked and usable, and the pictures under the screen's refresh: the surface then has
// the VRR present mode.
void ask(bool on) noexcept;
bool asked() noexcept;
int why_not() noexcept;
bool in_use() noexcept;
// The host's pictures a second given to the screen now (any thread; 0 not said: taken as under the refresh). at_top(): they fill the
// mode's refresh (within TopTolerance under it: 239.76 or 240 on 240 Hz), and VRR is then not in use (above).
constexpr double TopTolerance = 0.02;
void set_picture_rate(double hz) noexcept;
double picture_rate() noexcept;
bool at_top() noexcept;
// The CRT beam simulator wanted (gfx/crt.hpp wanted): VRR not in use whatever is asked (it presents every refresh of the screen's
// fixed rate with VSync); in use again as asked when it ends
void hold_off(bool on) noexcept;
bool fifo() noexcept;  // AURORA_VRR_PRESENT=fifo
Display display() noexcept;
double cap_hz() noexcept;  // 0 without a usable range
// Seen active: 1 the screen's refreshes follow the presents, 0 they do not (the mode's own rate: VRR is off in the driver or on the
// monitor, or something else is over the window), -1 not known (not in use, or no steady presents yet). Any thread.
int active() noexcept;
double measured_refreshes() noexcept;
double measured_presents() noexcept;
// Every present made (any thread): the measure's count
void note_present() noexcept;
// Aurora's thread, between two frames: true when the surface's present mode must be chosen again (in_use() changed)
bool changed() noexcept;
} // namespace aurora::screen::vrr
