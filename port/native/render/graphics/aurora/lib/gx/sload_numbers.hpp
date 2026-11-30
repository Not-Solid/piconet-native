#pragma once
// The scene load's NUMBERS (sload.cpp's own, render1-vk22): the host's bytes, a frame's record of them, the small matrices and the
// pass's numbers for a picture (sload_vk Params). Internal to lib/gx/sload*.cpp.
#include "gx.hpp"
#include "redraw.hpp"
#include "sload.hpp"
#include "sload_vk.hpp"

#include <array>
#include <cstddef>

namespace aurora::gx::sload::numbers {
inline constexpr u32 Machines = sload_vk::Machines;
// The host's bytes (v1: 520; v2 adds `world` and `motion`: 572; v3 `hud`: 576; v4 `extent`: 580; ~/projects/scene-load README 3)
struct Host {
  u32 flags = 0;
  s32 anchor = -1;
  float frame[12]{};
  float box[6]{};  // (render1-vk121: [1] alone read, the void's floor under the body; v1's box kept nothing real since)
  float clock = 0, sweep = 0, reach = 0, power = 1;
  float violet = 1, blue = 0.5f, colour = 1.1f;
  float dim = 0, voidLevel = 1, burners = 1;
  u32 machines = 0;
  float at[Machines][3]{};
  float look[9]{};
  float world[12]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // view -> world, this frame's (v2)
  float motion = 0;                                      // 0..1: the void's points, for a machine that moves (v2)
  float hud = 1;                                         // 0..1: the share of everything drawn after the world's place (v3)
  float extent = 0;  // the farthest drawn thing's distance inside the horizon, as the host latched it (v4; 0 none)
  // v5 (render1-vk135): THE MACHINE's OWN LOAD (FlagMachine): one machine un-built into what is behind it and built again, the same
  // look on its own clock. Its rows by their MARK: 1 + a racer (its BODY, BURNER, EFFECT draws marked so: the anchor's rule), or a
  // VIEW mark (3 << 8 | sub-kind: the host's own drawing so marked, the Garage stand's machine MENU_MARK(4)), exactly
  u32 machineMark = 0;
  float machineClock = 0, machineSweep = 0, machineReach = 1, machinePower = 1;  // seconds at its centre; its front; units
  float machineSteps[3]{};  // violet, blue, colour, seconds
  float machineAt[3]{};     // its centre in this frame's view
  // v6 (render1-vk165): THE CHANGE OWNS ITS COMMAND: the host's world change that sent it (its number for its whole life, 0 none), one
  // that ended since its last command (0 none), and the most built the world may be in this frame's pictures (seconds at the anchor)
  u32 change = 0, ended = 0;
  float allow = 0;
  s32 anchorTo = -1;  // the anchor of the world the change goes to (-1 not known): THE COVER's for a frame of that world
};
static_assert(offsetof(Host, look) == 484 && offsetof(Host, world) == 520 && offsetof(Host, hud) == 572 && offsetof(Host, extent) == 576 &&
              offsetof(Host, machineMark) == 580 && offsetof(Host, change) == 624 && sizeof(Host) == 640);
inline constexpr u32 FlagOn = 1;
inline constexpr u32 FlagMachine = 2;  // (v5) the machine's own load
inline constexpr u32 MachineBytes = 624;
inline constexpr u32 ChangeBytes = 640;  // (v6)

// A frame's command as its task needs it: the host's numbers and the stream's state there (the stream's thread writes one, the render
// worker reads it while its frame is drawn or held: the ring is far longer than the frames in flight)
struct Frame {
  Host host;
  float p[6]{};      // the perspective's p0..p5 (GXSetProjection's)
  float vp[4]{};     // the render viewport: left, top, width, height
  float depth[2]{};  // the viewport's depth range as the target has it: least, span
  float rate = 0;    // the clock's step a field (this frame's less the frame before's): a picture between's share of it
  float travel[2]{}, step[2]{};  // the anchor's way along its own x and z so far, and this frame's share of it
  float extent = 0;      // the sky comes up with the thing this far off (the host's v4 extent); 0: the horizon
  bool measure = false;  // the farthest drawn thing measured in this frame (the host still waits for it)
  float machineRate = 0;  // (v5) the machine's clock's step a field: a picture between's share of it
};

// ---- small matrices (row-major, column vectors; a 3x4's last row 0 0 0 1)
using M34 = std::array<float, 12>;
inline constexpr M34 Identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
M34 mul(const M34& a, const M34& b) noexcept;
M34 inverse(const M34& m) noexcept;  // (a rigid one's, or any with an invertible 3x3)
void apply(const M34& m, const float p[3], float out[3]) noexcept;
float env_float(const char* name, float otherwise);
// The pass's numbers for the picture drawn now: the true frame's (pic null), or a picture between's (the redraw's corrections: the
// anchor's machine's for the anchor, each machine's in `betweenMachines` for its place, the camera's for the world; its clock and way
// on by its share of a field). `seed`: the grain's
sload_vk::Params params_of(const Frame& f, const redraw::Picture* pic, u32 betweenMachines, u32 seed) noexcept;
// (v5) the machine's own load's numbers for the picture drawn now: its centre moved by the picture's correction of its rows (a racer's:
// the machine's; a VIEW mark's: the host's kind), its clock on by the picture's share of a field
sload_vk::Params machine_params_of(const Frame& f, const redraw::Picture* pic, u32 betweenMachines, u32 seed) noexcept;
} // namespace aurora::gx::sload::numbers
