// Pictures between two steps by drawing the true frame again. The game bakes its view into every position matrix on the CPU, so each
// world draw reaches the GPU as P * (V * M): a correction C = V_new * V_old^-1 after the modelview, P' = P * C, moves it by the camera's
// change; a machine i's draws take C_i = V_new * W_i * V_old^-1 (research/study-redraw.md). The projection sits in each draw's own uniform
// block, so a picture is the frame's uniforms with those patched, then the frame's passes encoded again.
//
// Which correction a draw takes comes from the draw's own data (the Vulkan re-draw's rules, VideoCommon/FrameRedrawTags.cpp, on Aurora's
// data):
//  - in a pass that ends in a copy smaller than half the picture (shadow pictures, portraits): none;
//  - marked as the host's drawing fixed to the view (a draw mark of kind AURORA_TAG_VIEW: the native menu over the race): none; with
//    the sub-kind AURORA_TAG_VIEW_FRAME (the menu's pages, standing in its camera's frame), the host's own correction (Host);
//  - orthographic (the HUD): none, but one over a machine that moved with it on the screen since the frame before (its name tag) is
//    shifted on the screen as the machine's place is (P' = S * P);
//  - an identity position matrix (the game put its vertices in the view: trails, arcs, flames, sparks) with every vertex within WholeNear
//    of one machine: that machine's; otherwise the camera's, its vertices near a machine first moved by that machine's own move, fully
//    within MoveFull units, less and less to none at MoveNone (a trail's head stays on its machine, its older points where they were);
//  - a model scaled 2 times or more standing 4 to 40 units straight up from a machine (its rank icon): the camera's, moved on as the
//    machine's place is (not turned with it);
//  - a position matrix whose translation is within Radius of a machine: that machine's; else the camera's.
// A machine's own move in the true view (what moves the vertices) is the camera's correction undone from the machine's:
// C^-1 * C_i = V_old * W_i * V_old^-1. Tuned numbers, from the Vulkan re-draw work and not re-tuned here: Radius 6, WholeNear 10,
// MoveFull 3 and MoveNone 8, the icon's 4 to 40 and 8 (2 cubed), the name tag's box and moves (Over, MovedWith).
#include "../fzr/fzr.hpp"
#include "../fzr/batch.hpp"
#include "../fzr/rec.hpp"
#include "redraw.hpp"
#include "sload.hpp"

#include <cmath>

#include "../gfx/encoding.hpp"
#include "../gfx/frame.hpp"
#include "../gfx/recording.hpp"
#include "../gfx/stagelog.hpp"
#include "../gfx/upload_read.hpp"
#include <aurora/gfx.hpp>
#include "rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)
#include "rt_parked.hpp"  // (ray tracing parked: was rt_live.hpp)
#include "gbuffer.hpp"
#include "mblur.hpp"
#include "../gfx/hash.hpp"

#include <algorithm>
#include <unordered_map>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#if defined(__x86_64__) || defined(_M_X64)
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#endif

namespace aurora::gx::redraw {
bool g_on = false;
bool g_live = false;

namespace {
constexpr float Radius = 6.f, WholeNearUnits = 10.f, MoveFull = 3.f, MoveNone = 8.f;
constexpr float MachineMoved = 0.1f;  // a machine's place in the world further than this from the frame before's: it moved
constexpr u32 MostWorldVertices = 1024;  // a world-space draw read for vertex-by-vertex moves: at most this many vertices
// a note's correction: None, World, ByVertex (the world's, its vertices moved), the host's of kind j (Host - j), machine i (0..), its
// icon (Icon + i), over it (Over + i)
constexpr int None = -1, World = -2, ByVertex = -3, Host = -10, Icon = 100, Over = 200;
// layer 1's (Request::layer): its camera's correction, its machine i's (LayerMachine + i)
constexpr int LayerWorld = -4, LayerMachine = 400;
constexpr int Object = -100;  // an object slot's (Object - slot): AURORA_TAG_OBJECT, by the mark alone
constexpr int Flat = -1000;   // a flat slot's (Flat - slot): AURORA_TAG_FLAT, a flat draw by the mark alone

Notes s_held;
// STEP F (nogx6c, fault (b): no motion blur in GONE): a true frame was held before (hold), whatever its notes. In GONE the world's
// draws are the parts' own (the engine's slots work out their own motion, batch.cpp core_upload) and nothing of the GX path notes
// them, so the held notes can be empty with a frame before: "no notes" is not "no frame before" there
bool s_heldAny = false;
// AURORA_GBUF: the request of the held frame's last picture drawn, and its index (-1 none: the true picture was the last shown)
Request s_shownRequest;
// Versus's split screen (decision 47): screens 1 to 3's own requests (their views, places; no pictures), made at each classify
std::array<Request, MostScreens - 1> s_screenRequest;
// a note's screen in a request: its own when the request told it, else screen 0
inline u32 screen_in(const Note& d, const Request& q) noexcept { return d.screen < q.screens ? d.screen : 0u; }
// the request as screen v sees it: its own view and places (screen 0: the request itself)
const Request& screen_request(const Request& q, u32 v) noexcept {
  return v == 0 || v >= q.screens ? q : s_screenRequest[v - 1];
}
void screen_requests(const Request& q) {
  for (u32 v = 1; v < q.screens; ++v) {
    Request& r = s_screenRequest[v - 1];
    r.machines = q.screen[v - 1].machines;
    r.at = q.screen[v - 1].at;
    r.view = q.screen[v - 1].view;
    r.hasView = true;
    r.objects = q.objects, r.flats = q.flats, r.layer = q.layer;
  }
}
// a picture as screen v sees it: its camera's and machines' corrections (screen 0: the picture itself)
void screen_picture(const Picture& p, u32 v, Picture& out) {
  out = p;
  out.camera = p.screenCamera[v - 1];
  out.machine = p.screenMachine[v - 1];
}
const Request* s_shownFrom = nullptr;
int s_shown = -1;
std::vector<int> s_class;  // the held frame's notes' corrections
bool s_classified = false;
const Request* s_classifiedFor = nullptr;
bool s_advanced = false;  // the flat draws' and the machines' places of the held frame taken for the next frame's
std::vector<u8> s_scratch;
std::vector<bool> s_dirty;  // a segment written moved in a picture of the held frame: written again (moved or not) in each after
std::string s_tablePath;
u32 s_testTexture = 0;
std::atomic<u64> s_tagged{0}, s_tagSame{0}, s_tagOther{0};
// (nogxE2) THE MARK CHECK (always on; a FAILURE line when any count but the fallbacks is non-zero; trykey.sh reads its last line):
// marked: race draws classed by the game's own mark (mark_class); fallback: perspective race draws with no mark, or a mark that
// names nothing the request has, classed by their data (counted, not a failure); effects: AURORA_TAG_EFFECT draws classed by their
// data (a decision: below); disagree: a draw whose mark names a machine of the request and whose class is not that machine's;
// joinOther: a draw joined into a note of another mark (one uniform: both take the first's correction); pairs / jumps: each
// machine-marked note's place on the screen against its machine's in one held frame's consecutive pictures (true, then each
// between), a jump: moved against it by more than 1 px (1080 lines); vertical: mostly up or down; worst in 1/1000 px
std::atomic<u64> s_mkMarked{0}, s_mkFallback{0}, s_mkEffects{0}, s_mkDisagree{0}, s_mkJoinOther{0}, s_mkPairs{0}, s_mkWorstMilliPx{0},
    s_mkPictures{0};
// (render1-vk118) THE MARK CHECK OVER THE ROWS: since stage 2's cut (c4e9b11) no draw is a note, and the check above counted nothing
// ("pictures checked 0 ... PASS"). The render worker tells each race row's mark and the class its slot took (mark_check_row): rows
// whose mark names a machine (body, burner, shadow), of them classed another way (a FAILURE, as a note's), and the machines' road
// shadows that name no machine (a FAILURE: what clings to a machine moved as the world, render1-vk118's doubled shadows); the effects
// by class (information)
std::atomic<u64> s_rwMarked{0}, s_rwDisagree{0}, s_rwShadowNone{0}, s_rwEffects{0}, s_rwEffectsMachine{0};
// (render1-vk119) the machines' place icons (a HUD mark with bits 16-23 1, sim_rules_picture.c mark_icon): rows, of them classed
// other than their machine's icon class (counted in "against their mark": a FAILURE), and icons naming no machine (a FAILURE)
std::atomic<u64> s_rwIcons{0}, s_rwIconNone{0};
u64 s_mkSaid = 0, s_mkFailSaid = 0;
// (render worker) THE TRACKS: each machine mark's things (a burner of a machine: its mark; every note of it in one group, its
// vertices' middle in the true view) followed over consecutive pictures, true and between, held frame after held frame; a KINK:
// the offset from its machine in a picture off the line from the picture before to the picture after by more than 1 px (1080
// lines), by their times (the held frame + the picture's fraction): the move of a thing fixed to its machine is smooth, so a kink
// is a place the pictures give it that its own machine's does not (the joined glows: the first quad's machine's). Counted by the
// picture the kink is at: a true one (also the game's own animation of the thing: flames pulse) or one between (the redraw's)
struct MkGroup { u32 tag; int c; float at[3]; double n; };
std::vector<MkGroup> s_mkGroups;
struct MkTrack { float o[2][2]; double t[2]; int n = 0; u64 seq = 0; bool between1 = false; };
std::unordered_map<u32, MkTrack> s_mkTracks;
u64 s_mkSeq = 0, s_mkHeld = 0;
std::atomic<u64> s_mkKinkTrue{0}, s_mkKinkBetween{0}, s_mkKinkBetweenV{0}, s_mkJoinData{0};
const Request* s_mkFor = nullptr;  // (render worker) the request the offsets are of (classify's with advance)
std::atomic<u64> s_host{0}, s_hostUnmarked{0};  // GX_AURORA_HOST_SCOPE's draws, and of them those not marked AURORA_TAG_VIEW
std::atomic<u64> s_objects{0};  // AURORA_TAG_OBJECT's draws with a slot told
std::atomic<u64> s_flats{0};  // AURORA_TAG_FLAT's
u64 s_hostUnmarkedSaid = 0;                       // (lines said of them: the first 20, then one a 600 frames)
// (render1-vk76: the check of the pictures between against the next true frame, AURORA_REDRAW_CHECK and its log and time
// switches, is gone: a wrong picture between is seen and fixed on the path, never checked beside it)
std::atomic<u64> s_feedCopy{0};  // the copy of the frame being decoded (note_feed)
std::vector<bool> s_classOff;  // the held frame's notes in an offscreen pass (classify)
std::atomic<u64> s_pictures{0}, s_world{0}, s_machine{0}, s_whole{0}, s_icon{0}, s_flat{0}, s_offscreen{0}, s_splits{0}, s_frames{0},
    s_bytes{0}, s_byVertex{0}, s_unreadable{0}, s_moved{0}, s_over{0}, s_written{0}, s_stood{0};

float be_float(const u8* p) noexcept {
  u32 v;
  std::memcpy(&v, p, 4);
  v = (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void put_be_float(u8* p, float f) noexcept {
  u32 v;
  std::memcpy(&v, &f, 4);
  v = (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
  std::memcpy(p, &v, 4);
}

bool identity(const std::array<float, 12>& m) noexcept {
  static constexpr std::array<float, 12> one{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  for (int i = 0; i < 12; ++i)
    if (std::fabs(m[i] - one[i]) > 1e-5f)
      return false;
  return true;
}

// a * b, 4x4 row-major
Matrix mul(const Matrix& a, const Matrix& b) noexcept {
  Matrix out{};
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 4; ++k)
      out[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + a[4 * r + 3] * b[12 + k];
  return out;
}

// The inverse of an affine 4x4 (last row 0 0 0 1); the identity when its 3x3 has none
Matrix inverse(const Matrix& m) noexcept {
  const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
  const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
  const double det = a * A + b * B + c * C;
  if (!(std::fabs(det) > 1e-12))
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const double r[9] = {A / det, -(b * i - c * h) / det, (b * f - c * e) / det,
                       B / det, (a * i - c * g) / det,  -(a * f - c * d) / det,
                       C / det, -(a * h - b * g) / det, (a * e - b * d) / det};
  Matrix out{};
  for (int row = 0; row < 3; ++row) {
    for (int k = 0; k < 3; ++k)
      out[4 * row + k] = static_cast<float>(r[3 * row + k]);
    out[4 * row + 3] = static_cast<float>(-(r[3 * row] * m[3] + r[3 * row + 1] * m[7] + r[3 * row + 2] * m[11]));
  }
  out[15] = 1;
  return out;
}

void apply(const Matrix& m, const float p[3], float out[3]) noexcept {
  for (int r = 0; r < 3; ++r)
    out[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
}

// A point of the view on the screen (normalized device coordinates, y up); false behind the eye
bool on_screen(const std::array<float, 16>& p, float x, float y, float z, float* sx, float* sy) noexcept {
  const float w = p[12] * x + p[13] * y + p[14] * z + p[15];
  if (!(w > 1e-4f))
    return false;
  *sx = (p[0] * x + p[1] * y + p[2] * z + p[3]) / w;
  *sy = (p[4] * x + p[5] * y + p[6] * z + p[7]) / w;
  return true;
}

// The machine all of a view-space draw's vertices lie near, or -1. Vertices at the eye itself (unused corners) are left out.
int whole_near(const Notes& n, const Note& d, const Request& q) noexcept {
  std::array<float, MostMachines> far2{};
  bool any = false;
  for (u32 v = 0; v < d.positions; ++v) {
    const float* p = &n.positions[(d.firstPosition + v) * 3];
    if (std::fabs(p[0]) + std::fabs(p[1]) + std::fabs(p[2]) < 1e-4f)
      continue;
    any = true;
    for (u32 i = 0; i < MostMachines; ++i) {
      const float dx = p[0] - q.at[i][0], dy = p[1] - q.at[i][1], dz = p[2] - q.at[i][2];
      far2[i] = std::max(far2[i], dx * dx + dy * dy + dz * dz);
    }
  }
  int best = -1;
  float nearest = WholeNearUnits * WholeNearUnits;
  for (u32 i = 0; i < MostMachines && any; ++i)
    if ((q.machines & (1u << i)) && far2[i] <= nearest) {
      nearest = far2[i];
      best = static_cast<int>(i);
    }
  return best;
}

int icon_over(const Note& d, const Request& q) noexcept {
  const auto& m = d.mtx;
  const float det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
  if (!(std::fabs(det) >= 8.f))
    return -1;
  for (u32 i = 0; i < MostMachines; ++i) {
    if (!(q.machines & (1u << i)))
      continue;
    const float x = m[3] - q.at[i][0], h = m[7] - q.at[i][1], z = m[11] - q.at[i][2];
    const float most = 1.f + 0.05f * h;
    if (h >= 4.f && h <= 40.f && x * x + z * z <= most * most)
      return static_cast<int>(i);
  }
  return -1;
}

// The name tags (FrameRedrawTags.cpp's Over and MovedWith): the frame before's flat draws (their first texture, vertex count and box)
// and its machines' places on the screen, since the HUD also lies over machines at times
struct FlatSeen {
  u32 texture, vertices, nth;  // nth: its place among the frame's flat draws of that texture
  float box[4];
};
std::vector<FlatSeen> s_flatBefore, s_flatNow;
std::array<std::array<float, 2>, MostMachines> s_screenBefore{}, s_screenNow{};
u32 s_screenBeforeOn = 0, s_screenNowOn = 0;
bool s_hasWorld = false;
std::array<float, 16> s_worldProj{};  // the world's projection (the first perspective draw's not offscreen)

// A flat draw's box on the screen (normalized device coordinates): x0, x1, y0, y1. False without float positions.
bool flat_box(const Notes& n, const Note& d, float box[4]) noexcept {
  if (d.positions == 0)
    return false;
  box[0] = box[2] = 1e30f;
  box[1] = box[3] = -1e30f;
  for (u32 v = 0; v < d.positions; ++v) {
    const float* p = &n.positions[(d.firstPosition + v) * 3];
    float w[3], sx, sy;
    for (int r = 0; r < 3; ++r)
      w[r] = d.mtx[4 * r] * p[0] + d.mtx[4 * r + 1] * p[1] + d.mtx[4 * r + 2] * p[2] + d.mtx[4 * r + 3];
    if (!on_screen(d.proj, w[0], w[1], w[2], &sx, &sy))
      return false;
    box[0] = std::min(box[0], sx);
    box[1] = std::max(box[1], sx);
    box[2] = std::min(box[2], sy);
    box[3] = std::max(box[3], sy);
  }
  return true;
}

// Whether the frame before had this draw (its texture's nth flat draw then) where machine i's move on the screen since then puts it
// (the HUD does not move with a machine; a name tag does). A machine that hardly moved on the screen: no.
bool moved_with(const Note& d, u32 nth, const float box[4], u32 i) noexcept {
  if (!(s_screenBeforeOn & s_screenNowOn & (1u << i)))
    return false;
  const float mx = s_screenNow[i][0] - s_screenBefore[i][0], my = s_screenNow[i][1] - s_screenBefore[i][1];
  if (std::fabs(mx) + std::fabs(my) < 0.01f)
    return false;
  for (const FlatSeen& s : s_flatBefore) {
    if (s.texture != d.texture || s.nth != nth)
      continue;
    const float bx = (box[0] + box[1] - s.box[0] - s.box[1]) / 2, by = (box[2] + box[3] - s.box[2] - s.box[3]) / 2;
    return s.vertices == d.positions && std::fabs(bx - mx) < 0.003f + 0.15f * std::fabs(mx) &&
           std::fabs(by - my) < 0.003f + 0.15f * std::fabs(my);
  }
  return false;
}

u32 nth_of(const Note& d) noexcept {
  u32 n = 0;
  for (const FlatSeen& s : s_flatNow)
    n += s.texture == d.texture;
  return n;
}

// The machine a flat draw is over (its name tag: drawn by the game at the machine's projected place, above it), or -1: a small box, its
// middle within 0.4 of the machine's place across, its foot from 0.05 below it to 0.9 above, that moved with the machine on the screen
// since the frame before.
int over(const Note& d, u32 nth, const float box[4], const Request& q, bool moving) noexcept {
  if (!s_hasWorld)
    return -1;
  const float middle = (box[0] + box[1]) / 2, foot = box[2];
  int best = -1;
  float nearest = 1e30f;
  for (u32 i = 0; i < MostMachines; ++i) {
    float mx, my;
    if (!(q.machines & (1u << i)) || !on_screen(s_worldProj, q.at[i][0], q.at[i][1], q.at[i][2], &mx, &my))
      continue;
    const float ax = middle - mx, ay = foot - my;
    if (box[1] - box[0] > 0.5f || box[3] - box[2] > 0.3f || std::fabs(ax) > 0.4f || ay < -0.05f || ay > 0.9f || !moving ||
        !moved_with(d, nth, box, i))
      continue;
    if (std::fabs(ax) + std::fabs(ay) < nearest) {
      nearest = std::fabs(ax) + std::fabs(ay);
      best = static_cast<int>(i);
    }
  }
  return best;
}

// Whether any of a draw's vertices lies within MoveNone of a machine in the view
bool near_machine(const Notes& n, const Note& d, const Request& q) noexcept {
  for (u32 v = 0; v < d.positions; ++v) {
    const float* p = &n.positions[(d.firstPosition + v) * 3];
    float w[3];
    for (int r = 0; r < 3; ++r)
      w[r] = d.mtx[4 * r] * p[0] + d.mtx[4 * r + 1] * p[1] + d.mtx[4 * r + 2] * p[2] + d.mtx[4 * r + 3];
    for (u32 i = 0; i < MostMachines; ++i) {
      const float dx = w[0] - q.at[i][0], dy = w[1] - q.at[i][1], dz = w[2] - q.at[i][2];
      if ((q.machines & (1u << i)) && dx * dx + dy * dy + dz * dz < MoveNone * MoveNone)
        return true;
    }
  }
  return false;
}

// What stands still in the world (a request with the true picture's view): the frame before's draws' matrices, its view and its
// machines' places. The game bakes the view into every draw's matrix: the course is drawn from the world's origin (its matrix is the
// view itself) and a standing model from its own, and a machine that comes within Radius of such an origin is not what moves it
// (Big Blue's start line lies at the world's origin: each machine crossing it took the whole course along in the pictures between).
std::vector<std::array<float, 12>> s_mtxBefore, s_mtxNow;  // sorted by the translation's x
std::array<float, 12> s_viewBefore{}, s_viewNow{};
bool s_viewBeforeOn = false, s_viewNowOn = false;
std::array<std::array<float, 3>, MostMachines> s_atBefore{}, s_atNow{};
u32 s_atBeforeOn = 0, s_atNowOn = 0;
std::array<double, 12> s_sinceBefore{};  // the frame before's view times this one's inverse: a place in this view, in that one
bool s_sinceOn = false;

float most_apart(float a, int i) noexcept { return i % 4 == 3 ? 0.02f + 1e-5f * std::fabs(a) : 2e-3f * std::max(1.f, std::fabs(a)); }
// a and b the same matrix, as near as two frames' arithmetic leaves a standing one
bool same(const std::array<float, 12>& a, const std::array<float, 12>& b) noexcept {
  for (int i = 0; i < 12; ++i)
    if (!(std::fabs(a[i] - b[i]) <= most_apart(a[i], i)))
      return false;
  return true;
}

// a times b's inverse, both 3x4 (an affine's rows); false when b has none
bool times_inverse(const std::array<float, 12>& a, const std::array<float, 12>& b, std::array<double, 12>& out) noexcept {
  const double m[9] = {b[0], b[1], b[2], b[4], b[5], b[6], b[8], b[9], b[10]};
  const double A = m[4] * m[8] - m[5] * m[7], B = -(m[3] * m[8] - m[5] * m[6]), C = m[3] * m[7] - m[4] * m[6];
  const double det = m[0] * A + m[1] * B + m[2] * C;
  if (!(std::fabs(det) > 1e-12))
    return false;
  const double r[9] = {A / det, -(m[1] * m[8] - m[2] * m[7]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
                       B / det, (m[0] * m[8] - m[2] * m[6]) / det,  -(m[0] * m[5] - m[2] * m[3]) / det,
                       C / det, -(m[0] * m[7] - m[1] * m[6]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
  double t[3];
  for (int k = 0; k < 3; ++k)
    t[k] = -(r[3 * k] * b[3] + r[3 * k + 1] * b[7] + r[3 * k + 2] * b[11]);
  for (int row = 0; row < 3; ++row) {
    for (int k = 0; k < 3; ++k)
      out[4 * row + k] = a[4 * row] * r[k] + a[4 * row + 1] * r[3 + k] + a[4 * row + 2] * r[6 + k];
    out[4 * row + 3] = a[4 * row] * t[0] + a[4 * row + 1] * t[1] + a[4 * row + 2] * t[2] + a[4 * row + 3];
  }
  return true;
}

// The frame's history of what stands, taken at its first request
void advance_standing(const Request& q) {
  s_mtxBefore.swap(s_mtxNow);
  s_mtxNow.clear();
  s_viewBefore = s_viewNow, s_viewBeforeOn = s_viewNowOn;
  s_atBefore = s_atNow, s_atBeforeOn = s_atNowOn;
  s_viewNow = q.view, s_viewNowOn = q.hasView;
  s_atNow = q.at, s_atNowOn = q.hasView ? q.machines : 0;
  s_sinceOn = s_viewBeforeOn && s_viewNowOn && times_inverse(s_viewBefore, s_viewNow, s_sinceBefore);
  if (!q.hasView)
    return;
  for (const Note& d : s_held.notes)
    if (d.perspective && !d.vertexMatrices && !gfx::redraw_pass_offscreen(d.pass) && !identity(d.mtx) &&
        (s_mtxNow.empty() || s_mtxNow.back() != d.mtx))
      s_mtxNow.push_back(d.mtx);
  std::sort(s_mtxNow.begin(), s_mtxNow.end(), [](const auto& a, const auto& b) { return a[3] < b[3]; });
}

// Whether a draw the rules give to machine i is the world's all the same: the world's own (its matrix the view itself), or one the
// frame before had at the same place in the world though that machine has moved since. Without the host's view, no; nor with both at
// rest: a machine at rest keeps its parts, and takes them along from its first move.
bool stands(const Note& d, u32 i, const Request& q) noexcept {
  if (!q.hasView || d.vertexMatrices)
    return false;
  if (same(q.view, d.mtx))
    return true;
  if (!s_sinceOn || !(s_atBeforeOn & q.machines & (1u << i)))
    return false;
  const auto& t = s_sinceBefore;
  double moved = 0;
  for (int r = 0; r < 3; ++r) {
    const double by = t[4 * r] * q.at[i][0] + t[4 * r + 1] * q.at[i][1] + t[4 * r + 2] * q.at[i][2] + t[4 * r + 3] - s_atBefore[i][r];
    moved += by * by;
  }
  if (!(moved > MachineMoved * MachineMoved))
    return false;
  std::array<float, 12> then;  // where the frame before had it, had it stood
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k)
      then[4 * r + k] = static_cast<float>(t[4 * r] * d.mtx[k] + t[4 * r + 1] * d.mtx[4 + k] + t[4 * r + 2] * d.mtx[8 + k] +
                                           (k == 3 ? t[4 * r + 3] : 0.0));
  const float apart = most_apart(then[3], 3);
  auto from = std::lower_bound(s_mtxBefore.begin(), s_mtxBefore.end(), then[3] - apart,
                               [](const std::array<float, 12>& m, float x) { return m[3] < x; });
  for (; from != s_mtxBefore.end() && (*from)[3] <= then[3] + apart; ++from)
    if (same(then, *from))
      return true;
  return false;
}

// (nogxE2) THE CLASS BY THE GAME'S OWN MARK (aurora_present.h AURORA_TAG_*; the game layer's rows, sim_rules_picture.c): a race draw
// the machine's own code draws (its body and parts, its burners, its shadow) under a mark naming machine i is machine i's, moved
// whole by that machine's move as the body is (a body's model standing over its machine as its rank icon: the icon's correction
// of that machine); a draw of the course's models, its scenery or a world glow is the world's. NoMark: the mark names nothing the
// request has, or is no such kind: the draw's data decides (the fallback below, counted). AURORA_TAG_EFFECT is left to its data
// (a DECISION, counted apart): an effect's mark names the machine it was queued under, but a trail's older points and the sparks
// it shed stand in the world (ByVertex moves each vertex by its nearest machine, fully near it, none past MoveNone)
constexpr int NoMark = -100000;
int mark_class(const Note& d, const Request& q) noexcept {
  const u32 kind = rt::tag_kind(d.tag), m = d.tag & 0xFFu;
  if (kind == rt::TagBody || kind == rt::TagBurner || kind == 7u) {  // (7: AURORA_TAG_SHADOW)
    if (m < 1 || m > MostMachines || !(q.machines & (1u << (m - 1))))
      return NoMark;
    if (kind == rt::TagBody && !d.vertexMatrices && icon_over(d, q) == static_cast<int>(m - 1))
      return Icon + static_cast<int>(m - 1);
    return static_cast<int>(m - 1);
  }
  if (kind == 4u || kind == 5u || kind == rt::TagGlow)  // (AURORA_TAG_COURSE, AURORA_TAG_SCENERY, AURORA_TAG_GLOW)
    return World;
  return NoMark;
}
// The middle of a note's vertices in the true view (its view-space positions; a model's: its matrix's place)
void note_middle(const Notes& n, const Note& d, float out[3]) noexcept {
  if (d.positions != 0 && identity(d.mtx) && !d.vertexMatrices) {
    double sum[3] = {0, 0, 0};
    for (u32 v = 0; v < d.positions; ++v)
      for (int a = 0; a < 3; ++a)
        sum[a] += n.positions[3 * (std::size_t{d.firstPosition} + v) + a];
    for (int a = 0; a < 3; ++a)
      out[a] = static_cast<float>(sum[a] / d.positions);
  } else {
    out[0] = d.mtx[3], out[1] = d.mtx[7], out[2] = d.mtx[11];
  }
}
// (nogxE2) one picture's places of the held frame's groups pushed onto their tracks (`corr`: the picture's machine corrections, null
// the true picture; `t`: its time in fields)
void mk_push(const Request& q, const std::array<Matrix, MostMachines>* corr, double t, bool between) noexcept {
  ++s_mkSeq;
  u64 worst = 0;
  for (const MkGroup& g : s_mkGroups) {
    float at[3], bt[3], nx, ny, bx, by;
    if (corr != nullptr) {
      apply((*corr)[g.c], g.at, at);
      apply((*corr)[g.c], q.at[g.c].data(), bt);
    } else {
      std::memcpy(at, g.at, sizeof at);
      std::memcpy(bt, q.at[g.c].data(), sizeof bt);
    }
    MkTrack& k = s_mkTracks[g.tag];
    if (k.seq + 1 != s_mkSeq)
      k.n = 0;  // (not in the picture before: a new track)
    k.seq = s_mkSeq;
    if (!on_screen(s_worldProj, at[0], at[1], at[2], &nx, &ny) || !on_screen(s_worldProj, bt[0], bt[1], bt[2], &bx, &by) ||
        std::fabs(nx) > 1.f || std::fabs(ny) > 1.f || std::fabs(bx) > 1.f || std::fabs(by) > 1.f) {
      k.n = 0;
      continue;
    }
    // (the place it is drawn at: the track of what the player sees; against its machine's place when AURORA_REDRAW_MARK_REL=1)
    static const bool rel = [] {
      const char* v = std::getenv("AURORA_REDRAW_MARK_REL");
      return v != nullptr && v[0] == '1';
    }();
    const float o[2] = {(nx - (rel ? bx : 0.f)) * 540.f, (ny - (rel ? by : 0.f)) * 540.f};
    // AURORA_REDRAW_MARK_DUMP=A-B (a test): every track's place and its machine's, held frames A to B, a line each
    static const std::array<u64, 2> dump = [] {
      std::array<u64, 2> r{1, 0};
      if (const char* v = std::getenv("AURORA_REDRAW_MARK_DUMP"))
        std::sscanf(v, "%llu-%llu", reinterpret_cast<unsigned long long*>(&r[0]), reinterpret_cast<unsigned long long*>(&r[1]));
      return r;
    }();
    if (s_mkHeld >= dump[0] && s_mkHeld <= dump[1])
      std::fprintf(stderr, "[mkdump] %llu %06x %d %s %.4f %.3f %.3f %.5f %.5f\n", (unsigned long long)s_mkSeq, g.tag, g.c,
                   between ? "b" : "t", t, nx * 540.f, ny * 540.f, bx * 540.f, by * 540.f);
    if (k.n >= 2 && t > k.t[0] + 1e-6) {
      const double w = (k.t[0] - k.t[1]) / (t - k.t[1]);
      const double ex = k.o[0][0] - (k.o[1][0] + (o[0] - k.o[1][0]) * w), ey = k.o[0][1] - (k.o[1][1] + (o[1] - k.o[1][1]) * w);
      const double px = std::sqrt(ex * ex + ey * ey);
      s_mkPairs.fetch_add(1, std::memory_order_relaxed);
      if (k.between1)
        worst = std::max<u64>(worst, static_cast<u64>(px * 1000.0));
      if (px > 1.0) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 40)
          std::fprintf(stderr, "[redraw] THE MARK CHECK kink: mark %06x machine %d at a %s picture: %.2f px off (x %.2f y %.2f); offsets "
                       "%.2f,%.2f (t %.3f) %.2f,%.2f (t %.3f) %.2f,%.2f (t %.3f); machine on the screen %.3f,%.3f\n", g.tag, g.c,
                       k.between1 ? "between" : "true", px, ex, ey, k.o[1][0], k.o[1][1], k.t[1], k.o[0][0], k.o[0][1], k.t[0], o[0], o[1], t, bx, by);
        if (k.between1) {
          s_mkKinkBetween.fetch_add(1, std::memory_order_relaxed);
          s_mkKinkBetweenV.fetch_add(std::fabs(ey) >= std::fabs(ex), std::memory_order_relaxed);
        } else {
          s_mkKinkTrue.fetch_add(1, std::memory_order_relaxed);
        }
      }
    }
    k.o[1][0] = k.o[0][0], k.o[1][1] = k.o[0][1], k.t[1] = k.t[0];
    k.o[0][0] = o[0], k.o[0][1] = o[1], k.t[0] = t, k.between1 = between;
    k.n = std::min(k.n + 1, 2);
  }
  for (u64 w = s_mkWorstMilliPx.load(); worst > w && !s_mkWorstMilliPx.compare_exchange_weak(w, worst);) {
  }
}
// (nogxE2) THE MARK CHECK's line: every 600 held frames, and at once when a failure count grew (at most 20 such lines)
void mark_check_line(bool force) noexcept {
  const u64 fail = s_mkDisagree.load() + s_mkJoinOther.load() + s_rwDisagree.load() + s_rwShadowNone.load() + s_rwIconNone.load();
  static u64 failSaid = 0;
  const bool grew = fail > failSaid && s_mkFailSaid < 20;
  if (!force && !grew && s_frames.load() % 600 != 0)
    return;
  if (grew)
    ++s_mkFailSaid, failSaid = fail;
  ++s_mkSaid;
  std::fprintf(stderr, "[redraw] THE MARK CHECK%s: held frames %llu, pictures checked %llu; ROWS: classed by their mark %llu, FAILURES: "
               "against their mark %llu, machines' road shadows naming no machine %llu, place icons naming no machine %llu; effects %llu (a machine's %llu); place icons %llu; NOTES: "
               "draws classed by their mark %llu, by their data "
               "(no mark, or none the picture has) %llu, effects by their data %llu; FAILURES: class against its mark %llu, joined "
               "into another machine's note %llu; INFORMATION: joined notes of a kind by its data %llu, places checked %llu, kinks over 1 px at a "
               "picture between %llu (vertical %llu; worst %.3f px), at a true picture %llu (the things' own 60 Hz animation shows as both: "
               "tools/mkphase.py on AURORA_REDRAW_MARK_DUMP tells it from a wrong correction)\n",
               fail != 0 ? " FAILURE" : " PASS", (unsigned long long)s_frames.load(), (unsigned long long)s_mkPictures.load(),
               (unsigned long long)s_rwMarked.load(), (unsigned long long)s_rwDisagree.load(), (unsigned long long)s_rwShadowNone.load(),
               (unsigned long long)s_rwIconNone.load(), (unsigned long long)s_rwEffects.load(), (unsigned long long)s_rwEffectsMachine.load(),
               (unsigned long long)s_rwIcons.load(), (unsigned long long)s_mkMarked.load(), (unsigned long long)s_mkFallback.load(), (unsigned long long)s_mkEffects.load(),
               (unsigned long long)s_mkDisagree.load(), (unsigned long long)s_mkJoinOther.load(), (unsigned long long)s_mkJoinData.load(),
               (unsigned long long)s_mkPairs.load(),
               (unsigned long long)s_mkKinkBetween.load(), (unsigned long long)s_mkKinkBetweenV.load(), s_mkWorstMilliPx.load() / 1000.0,
               (unsigned long long)s_mkKinkTrue.load());
}
// A layer 1 draw's class by the layer's own request (classify)
int layer_class(const Note& d, const Request& q) noexcept {
  if (!d.perspective || gfx::redraw_pass_offscreen(d.pass))
    return None;
  Request l;  // (whole_near's view of the layer's machines)
  l.machines = q.layer.machines;
  l.at = q.layer.at;
  if (identity(d.mtx) && !d.vertexMatrices) {
    const int i = d.positions != 0 ? whole_near(s_held, d, l) : -1;
    return i >= 0 ? LayerMachine + i : LayerWorld;
  }
  if (!d.vertexMatrices && same(q.layer.view, d.mtx))
    return LayerWorld;
  int c = LayerWorld;
  float nearest = Radius * Radius;
  for (u32 i = 0; i < MostMachines; ++i) {
    if (!(l.machines & (1u << i)))
      continue;
    const float dx = d.mtx[3] - l.at[i][0], dy = d.mtx[7] - l.at[i][1], dz = d.mtx[11] - l.at[i][2];
    const float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 < nearest) {
      nearest = d2;
      c = LayerMachine + static_cast<int>(i);
    }
  }
  return c;
}

// The held frame's draws, for a request. `advance`: the first for this frame (its flat draws and machines' places become the frame
// before's for the next); a request again for the same frame (a test's still) keeps the history as it is.
void classify(const Request& qAll, bool advance) {
  const Request& q = qAll;
  screen_requests(qAll);
  s_class.assign(s_held.notes.size(), World);
  s_classOff.assign(s_held.notes.size(), false);
  for (std::size_t k = 0; k < s_held.notes.size(); ++k)
    s_classOff[k] = gfx::redraw_pass_offscreen(s_held.notes[k].pass);
  s_hasWorld = false;
  for (const Note& d : s_held.notes)
    if (d.perspective && !gfx::redraw_pass_offscreen(d.pass)) {
      s_worldProj = d.proj;
      s_hasWorld = true;
      break;
    }
  if (advance) {
    std::swap(s_flatBefore, s_flatNow);
    s_flatNow.clear();
    s_screenBefore = s_screenNow;
    s_screenBeforeOn = s_screenNowOn;
    s_screenNowOn = 0;
    for (u32 i = 0; i < MostMachines && s_hasWorld; ++i)
      if ((q.machines & (1u << i)) && on_screen(s_worldProj, q.at[i][0], q.at[i][1], q.at[i][2], &s_screenNow[i][0], &s_screenNow[i][1]))
        s_screenNowOn |= 1u << i;
    advance_standing(q);
  }
  // (a classification again for the same frame finds its flat draws' places among those already taken)
  std::vector<FlatSeen> taken;
  if (!advance)
    taken.swap(s_flatNow);
  u64 world = 0, machine = 0, whole = 0, icon = 0, flat = 0, offscreen = 0, byVertex = 0, unreadable = 0, overs = 0, stood = 0;
  u64 tagged = 0, tagSame = 0, tagOther = 0, host = 0, hostUnmarked = 0, objects = 0, flats = 0;
  u64 marked = 0, fallback = 0, effects = 0, disagree = 0;  // (nogxE2: the mark check)
  for (std::size_t k = 0; k < s_held.notes.size(); ++k) {
    const Note& d = s_held.notes[k];
    const Request& q = screen_request(qAll, screen_in(d, qAll));  // (split screen: its own screen's view and places)
    int c = World;
    if (d.layer == 1 && q.layer.on) {
      // the outgoing race's draws (GX_AURORA_LAYER 1) by its own request (aurora_present_redraw_layer), as the shown race's are by
      // theirs: a draw within Radius of one of its machines (or, in its view's space, all of it near one) that machine's; its
      // view's own draws (the course, from the world's origin) and the rest its camera's. Its small copies (its shadows'
      // pictures) and its flat draws as drawn
      c = layer_class(d, q);
      ++(d.perspective ? offscreen : flat);
    } else if (d.layer != 0) {
      // another race's draws (GX_AURORA_LAYER): the outgoing race's perspective ones by its own camera's correction (the
      // host's kind it gave), its followed machine's as drawn (the camera follows it); the warm-up's as drawn
      const bool followed = d.layerFollowed >= 0 && rt::tag_machine(d.tag) == static_cast<u32>(d.layerFollowed) &&
                            (rt::tag_kind(d.tag) == 1 || rt::tag_kind(d.tag) == 2 || rt::tag_kind(d.tag) == 7);   // (body, burner, shadow)
      c = d.layer == 1 && d.perspective && !followed && d.layerHost >= 0 && d.layerHost < static_cast<int>(HostKinds) &&
                  !gfx::redraw_pass_offscreen(d.pass)
              ? Host - d.layerHost
              : None;
      ++(d.perspective ? offscreen : flat);
    } else if (d.host) {
      // the host's own drawing (GX_AURORA_HOST_SCOPE): whatever game code it ran, as the true picture has it, or moved by the
      // host's correction its AURORA_TAG_VIEW mark's sub-kind names; never the race's camera or a race machine's. A draw in it
      // with another mark (a game span the host's marks did not cover) is counted and said: it is drawn as the host's all the same
      const bool view = rt::tag_kind(d.tag) == rt::TagView;
      const u32 sub = view ? d.tag & 0xFFu : 0u;
      c = sub >= 1 && sub <= HostKinds && d.perspective ? Host - static_cast<int>(sub - 1) : None;
      ++host;
      hostUnmarked += !view;
      ++(d.perspective ? offscreen : flat);
    } else if (rt::tag_kind(d.tag) == rt::TagView) {
      // the host's drawing fixed to the view (aurora_present.h AURORA_TAG_VIEW): as the true picture has it; a perspective one in its
      // camera's frame (sub-kind 1 + j, in any pass: the menu's words and the mask its backing is made from move alike): the host's
      // correction j (2D, the backing's lay and the scene's put-back, stays)
      const u32 sub = d.tag & 0xFFu;
      c = sub >= 1 && sub <= HostKinds && d.perspective ? Host - static_cast<int>(sub - 1) : None;
      ++(d.perspective ? offscreen : flat);
    } else if (gfx::redraw_pass_offscreen(d.pass)) {
      c = None;
      ++(d.perspective ? offscreen : flat);
    } else if (d.perspective && rt::tag_kind(d.tag) == rt::TagObject && (d.tag & 0xFFu) >= 1 && (d.tag & 0xFFu) <= q.objects) {
      // a thing with a slot of its own (aurora_present.h AURORA_TAG_OBJECT), its correction told: by the mark alone, whatever its
      // matrix or its vertices look like (a model, a sprite placed in the view). A slot not told falls to its data's class below
      c = Object - static_cast<int>((d.tag & 0xFFu) - 1);
      ++objects;
    } else if (!d.perspective && rt::tag_kind(d.tag) == rt::TagFlat && (d.tag & 0xFFu) >= 1 && (d.tag & 0xFFu) <= q.flats) {
      // a part of the game's 2D with a slot of its own (aurora_present.h AURORA_TAG_FLAT), its correction told: by the mark alone.
      // A slot not told stays as drawn, below
      c = Flat - static_cast<int>((d.tag & 0xFFu) - 1);
      ++flat;
      ++flats;
    } else if (!d.perspective) {
      c = None;
      ++flat;
      float box[4];
      if (flat_box(s_held, d, box)) {
        const u32 nth = nth_of(d);
        s_flatNow.push_back({d.texture, d.positions, nth, {box[0], box[1], box[2], box[3]}});
        if (const int i = over(d, nth, box, q, true); i >= 0) {
          c = Over + i;
          ++overs;
        }
      }
    } else if (const int mk = mark_class(d, q); mk != NoMark) {
      // (nogxE2, the owner's "engine lights flicker vertically at 240"; nogxD2's burner rule made general) by the game's own mark
      c = mk;
      ++(mk == World ? world : mk >= Icon ? icon : machine);
      ++marked;
    } else if (identity(d.mtx) && !d.vertexMatrices) {
      if (d.positions == 0) {
        ++unreadable;  // no float positions: the camera's
      } else if (const int i = whole_near(s_held, d, q); i >= 0) {
        c = i;
        ++whole;
      } else {
        c = ByVertex;
        ++byVertex;
      }
    } else if (const int i = d.vertexMatrices ? -1 : icon_over(d, q); i >= 0 && !stands(d, static_cast<u32>(i), q)) {
      c = Icon + i;
      ++icon;
    } else {
      float nearest = Radius * Radius;
      for (u32 i = 0; i < MostMachines; ++i) {
        if (!(q.machines & (1u << i)))
          continue;
        const float dx = d.mtx[3] - q.at[i][0], dy = d.mtx[7] - q.at[i][1], dz = d.mtx[11] - q.at[i][2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < nearest) {
          nearest = d2;
          c = static_cast<int>(i);
        }
      }
      if (c >= 0 && stands(d, static_cast<u32>(c), q)) {
        c = World;  // near a machine, and no part of it
        ++stood;
      }
      if (c >= 0)
        ++machine;
      else if (d.positions != 0 && !d.vertexMatrices && near_machine(s_held, d, q)) {
        c = ByVertex;  // a world-space draw near a machine (an arc between two): moved vertex by vertex as a view-space one
        ++byVertex;
      }
    }
    world += c == World || c == ByVertex;
    s_class[k] = c;
    if (d.layer == 0 && !d.host && d.perspective && !s_classOff[k] && rt::tag_kind(d.tag) != rt::TagView &&
        rt::tag_kind(d.tag) != rt::TagObject && mark_class(d, q) == NoMark)
      ++(rt::tag_kind(d.tag) == 6u ? effects : fallback);
    if (const u32 mm = d.tag & 0xFFu, kd = rt::tag_kind(d.tag);
        d.layer == 0 && !d.host && d.perspective && !s_classOff[k] && (kd == rt::TagBody || kd == rt::TagBurner || kd == 7u) &&
        mm >= 1 && mm <= MostMachines && (q.machines & (1u << (mm - 1))) && c != static_cast<int>(mm - 1) && c != Icon + static_cast<int>(mm - 1))
      ++disagree;
    if (const u32 m = d.tag & 0xFFu; m != 0 && ((d.tag >> 8) & 0xFFu) == 1) {  // (the marks' check, a body's: rt_format.hpp tag_machine, TagBody)
      ++tagged;
      tagSame += c == static_cast<int>(m - 1);
      tagOther += c >= 0 && c < static_cast<int>(MostMachines) && c != static_cast<int>(m - 1);
    }
  }
  if (!advance)
    s_flatNow.swap(taken);
  if (advance) {  // (nogxE2, the mark check) each machine-marked note's offset from its machine in the true picture
    s_mkFor = &q;
    s_mkGroups.clear();
    for (std::size_t k = 0; k < s_held.notes.size() && s_hasWorld; ++k) {
      const Note& d = s_held.notes[k];
      const int c = s_class[k];
      const u32 m = d.tag & 0xFFu, kind = rt::tag_kind(d.tag);
      if (c < 0 || c >= static_cast<int>(MostMachines) || m != static_cast<u32>(c) + 1u || !d.perspective || kind == rt::TagBody)
        continue;
      float at[3];
      note_middle(s_held, d, at);
      const double n = std::max<u32>(d.positions, 1u);
      auto it = std::find_if(s_mkGroups.begin(), s_mkGroups.end(), [&](const MkGroup& g) { return g.tag == (d.tag & 0x00FFFFFFu); });
      if (it == s_mkGroups.end())
        s_mkGroups.push_back({d.tag & 0x00FFFFFFu, c, {at[0] * static_cast<float>(n), at[1] * static_cast<float>(n), at[2] * static_cast<float>(n)}, n});
      else
        for (int a = 0; a < 3; ++a)
          it->at[a] += at[a] * static_cast<float>(n), it->n += n;
    }
    for (MkGroup& g : s_mkGroups)
      for (int a = 0; a < 3; ++a)
        g.at[a] = static_cast<float>(g.at[a] / g.n);
    ++s_mkHeld;
    mk_push(q, nullptr, static_cast<double>(s_mkHeld), false);
  }
  if (advance) {  // (the counts once a frame)
    s_world += world, s_machine += machine, s_whole += whole, s_icon += icon, s_flat += flat, s_offscreen += offscreen;
    s_byVertex += byVertex, s_unreadable += unreadable, s_over += overs, s_stood += stood;
    s_tagged += tagged, s_tagSame += tagSame, s_tagOther += tagOther;
    s_mkMarked += marked, s_mkFallback += fallback, s_mkEffects += effects, s_mkDisagree += disagree;
    s_host += host, s_hostUnmarked += hostUnmarked, s_objects += objects, s_flats += flats;
    // a frame whose host drawing had draws not marked as the host's: said (a health check of the host's marks)
    if (hostUnmarked != 0 && (s_hostUnmarkedSaid < 20 || s_frames % 600 == 0)) {
      ++s_hostUnmarkedSaid;
      std::fprintf(stderr, "[redraw] host drawing: %llu of its %llu draws not marked as the host's (frame %llu of the redraw); drawn as the host's\n",
                   static_cast<unsigned long long>(hostUnmarked), static_cast<unsigned long long>(host),
                   static_cast<unsigned long long>(s_frames.load()));
    }
    ++s_frames;
    mark_check_line(false);
  }
}

// A test's table of the held frame's draws: what each is, its correction, and where its view-space vertices are against the nearest
// machine (written on a thread of its own)
void write_table(const Request& q, std::string path) {
  std::string out = "note,class,perspective,pass,offscreen,vertex_matrices,positions,segments,tx,ty,tz,det,texture,machine,near,far,"
                    "box_x0,box_x1,box_y0,box_y1,eye_vertices,layer,tag,host\n";
  std::vector<u32> segs(s_held.notes.size(), 0);
  for (const Segment& s : s_held.segments)
    ++segs[s.note];
  char line[512];
  for (std::size_t k = 0; k < s_held.notes.size(); ++k) {
    const Note& d = s_held.notes[k];
    const auto& m = d.mtx;
    const float det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
    int machine = -1;
    float closest = 1e30f, farthest = 0;
    // (a layer 1 draw against its own race's machines, when told: Request::layer)
    const bool own = d.layer == 1 && q.layer.on;
    const auto& qat = own ? q.layer.at : q.at;
    const u32 qmachines = own ? q.layer.machines : q.machines;
    for (u32 v = 0; v < d.positions && d.perspective; ++v) {
      const float* p = &s_held.positions[(d.firstPosition + v) * 3];
      float w[3];
      for (int r = 0; r < 3; ++r)
        w[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
      for (u32 i = 0; i < MostMachines; ++i) {
        if (!(qmachines & (1u << i)))
          continue;
        const float dx = w[0] - qat[i][0], dy = w[1] - qat[i][1], dz = w[2] - qat[i][2];
        const float dd = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dd < closest)
          closest = dd, machine = static_cast<int>(i);
      }
    }
    u32 eye = 0;
    for (u32 v = 0; v < d.positions && machine >= 0; ++v) {
      const float* p = &s_held.positions[(d.firstPosition + v) * 3];
      if (std::fabs(p[0]) + std::fabs(p[1]) + std::fabs(p[2]) < 1e-4f) {
        ++eye;
        continue;
      }
      float w[3];
      for (int r = 0; r < 3; ++r)
        w[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
      const float dx = w[0] - qat[machine][0], dy = w[1] - qat[machine][1], dz = w[2] - qat[machine][2];
      farthest = std::max(farthest, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    float box[4] = {0, 0, 0, 0};
    if (!d.perspective) {
      flat_box(s_held, d, box);
    } else if (d.positions != 0) {
      box[0] = box[2] = 1e30f;
      box[1] = box[3] = -1e30f;
      for (u32 v = 0; v < d.positions; ++v) {
        const float* p = &s_held.positions[(d.firstPosition + v) * 3];
        float w[3], sx, sy;
        for (int r = 0; r < 3; ++r)
          w[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
        if ((std::fabs(p[0]) + std::fabs(p[1]) + std::fabs(p[2]) < 1e-4f) || !on_screen(d.proj, w[0], w[1], w[2], &sx, &sy))
          continue;
        box[0] = std::min(box[0], sx), box[1] = std::max(box[1], sx), box[2] = std::min(box[2], sy), box[3] = std::max(box[3], sy);
      }
    }
    std::snprintf(line, sizeof line, "%zu,%d,%d,%u,%d,%d,%u,%u,%.2f,%.2f,%.2f,%.3f,%08X,%d,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f,%u,%u,%06X,%d\n", k,
                  s_class[k], d.perspective ? 1 : 0, d.pass, gfx::redraw_pass_offscreen(d.pass) ? 1 : 0, d.vertexMatrices ? 1 : 0,
                  d.positions, segs[k], m[3], m[7], m[11], det, d.texture, machine, closest, farthest, box[0], box[1], box[2], box[3], eye,
                  static_cast<unsigned>(d.layer), d.tag & 0xFFFFFFu, d.host ? 1 : 0);
    out += line;
  }
  out += "machines";
  for (u32 i = 0; i < MostMachines; ++i)
    if (q.machines & (1u << i)) {
      std::snprintf(line, sizeof line, ",%u:%.2f:%.2f:%.2f", i, q.at[i][0], q.at[i][1], q.at[i][2]);
      out += line;
    }
  out += "\n";
  if (q.layer.on) {
    out += "layer machines";
    for (u32 i = 0; i < MostMachines; ++i)
      if (q.layer.machines & (1u << i)) {
        std::snprintf(line, sizeof line, ",%u:%.2f:%.2f:%.2f", i, q.layer.at[i][0], q.layer.at[i][1], q.layer.at[i][2]);
        out += line;
      }
    out += "\n";
  }
  std::thread([out = std::move(out), path = std::move(path)] {
    if (FILE* f = std::fopen(path.c_str(), "w")) {
      std::fwrite(out.data(), 1, out.size(), f);
      std::fclose(f);
    }
  }).detach();
}

// The view-space draws' vertices of a picture, each near a machine moved by that machine's own move (`motion`): fully within MoveFull
// units of its place in the true view, less and less to none at MoveNone; written into the frame's vertex buffer.
void move_vertices(const Request& qAll, const std::array<Matrix, MostMachines>* motions) {
  if (s_dirty.size() != s_held.segments.size())
    s_dirty.assign(s_held.segments.size(), false);
  u64 moved = 0, written = 0;
  for (std::size_t n = 0; n < s_held.segments.size(); ++n) {
    const Segment& s = s_held.segments[n];
    if (s_class[s.note] != ByVertex || s.alignedBytes == 0)
      continue;
    const u32 screen = screen_in(s_held.notes[s.note], qAll);  // (split screen: its own screen's places and moves)
    const Request& q = screen_request(qAll, screen);
    const auto& motion = motions[screen];
    s_scratch.assign(s_held.bytes.begin() + s.bytesAt, s_held.bytes.begin() + s.bytesAt + s.alignedBytes);
    // a world-space draw's vertices into the view and back (its position matrix and that one's inverse)
    const auto& m = s_held.notes[s.note].mtx;
    const bool model = !identity(m);
    const Matrix toView{m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], 0, 0, 0, 1};
    const Matrix toModel = model ? inverse(toView) : toView;
    // a line draw (an arc from a machine): the machine its nearest vertex is within WholeNear of, all of it moved with that one
    int whole = -1;
    if (s.lines) {
      float nearest = WholeNearUnits * WholeNearUnits;
      for (u32 v = 0; v < s.count; ++v) {
        const u8* at = s_scratch.data() + (s.vertexAt - s.alignedAt) + static_cast<std::size_t>(v) * s.stride + s.positionAt;
        const float raw[3] = {be_float(at), be_float(at + 4), be_float(at + 8)};
        float p[3] = {raw[0], raw[1], raw[2]};
        if (model)
          apply(toView, raw, p);
        for (u32 i = 0; i < MostMachines; ++i) {
          const float dx = p[0] - q.at[i][0], dy = p[1] - q.at[i][1], dz = p[2] - q.at[i][2];
          const float d2 = dx * dx + dy * dy + dz * dz;
          if ((q.machines & (1u << i)) && d2 < nearest)
            nearest = d2, whole = static_cast<int>(i);
        }
      }
    }
    bool any = false;
    for (u32 v = 0; v < s.count && s_testTexture != 1 && s_testTexture != s_held.notes[s.note].texture; ++v) {
      u8* where = s_scratch.data() + (s.vertexAt - s.alignedAt) + static_cast<std::size_t>(v) * s.stride + s.positionAt;
      const float raw[3] = {be_float(where), be_float(where + 4), be_float(where + 8)};
      float p[3] = {raw[0], raw[1], raw[2]};
      if (model)
        apply(toView, raw, p);
      int best = whole;
      float nearest = MoveNone * MoveNone;
      for (u32 i = 0; i < MostMachines && !s.lines; ++i) {
        if (!(q.machines & (1u << i)))
          continue;
        const float dx = p[0] - q.at[i][0], dy = p[1] - q.at[i][1], dz = p[2] - q.at[i][2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < nearest) {
          nearest = d2;
          best = static_cast<int>(i);
        }
      }
      if (best < 0)
        continue;
      const float w = s.lines ? 1.f : std::clamp((MoveNone - std::sqrt(nearest)) / (MoveNone - MoveFull), 0.f, 1.f);
      float to[3], o[3], back[3];
      apply(motion[best], p, to);
      for (int r = 0; r < 3; ++r)
        o[r] = p[r] + w * (to[r] - p[r]);
      if (s_testTexture == 3)
        o[1] += 3.f;  // (a test: every moved vertex 3 units up)
      if (o[0] == p[0] && o[1] == p[1] && o[2] == p[2])
        std::memcpy(back, raw, sizeof back);  // (not moved: the bytes as they were)
      else if (model)
        apply(toModel, o, back);
      else
        std::memcpy(back, o, sizeof back);
      for (int r = 0; r < 3; ++r)
        put_be_float(where + 4 * r, back[r]);
      ++moved;
      any = true;
    }
    if (any || s_dirty[n]) {
      gfx::redraw_write_vertices(s.alignedAt, s_scratch.data(), s.alignedBytes);
      written += s.alignedBytes;
      s_dirty[n] = any;
    }
  }
  s_moved += moved;
  s_written += written;
}

// p = p * c (a correction after the modelview)
void times(float* p, const Matrix& c) noexcept {
  float out[16];
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 4; ++k)
      out[4 * r + k] = p[4 * r] * c[k] + p[4 * r + 1] * c[4 + k] + p[4 * r + 2] * c[8 + k] + p[4 * r + 3] * c[12 + k];
  std::memcpy(p, out, sizeof out);
}
// p = (a move of dx, dy on the screen) * p
void shifted(float* p, float dx, float dy) noexcept {
  for (int k = 0; k < 4; ++k) {
    p[k] += dx * p[12 + k];
    p[4 + k] += dy * p[12 + k];
  }
}
} // namespace

// (render1-vk141) A ROW AGAINST ITS MARK, NAMED: the first 32 of a run, each a line (the check's FAILURE says how many; these say which):
// its mark (kind, sub, machine), the class it took and its mark's, the game function that draws that kind, its row path (immediate or
// a model's), its slot flags (still, flat), the true frame (its copy) and the held frame
static std::atomic<int> s_rwNamed{0};
static const char* kind_drawer(uint32_t kind, uint32_t sub) noexcept {
  switch (kind) {
  case 1: return "CarDisp fn_1_84860 (the body)";
  case 2: return "fn_1_98F28 (the burner's draw callback)";
  case 7: return sub == 1 ? "fn_1_571E8 (the road decal)" : "CarShadowPreRend fn_1_568F8 (the shadow picture)";
  case 8: return "fn_1_129D9C (a place icon)";
  default: return "?";
  }
}
static void name_row(uint32_t mark, uint32_t cls, uint32_t want, uint32_t why) noexcept {
  if (s_rwNamed.fetch_add(1, std::memory_order_relaxed) >= 32)
    return;
  const uint32_t kind = mark >> 8 & 0xFFu, sub = mark >> 16 & 0xFFu;
  std::fprintf(stderr, "[redraw] a row against its mark: mark %06x (kind %u, sub %u, machine %u), class %u, its mark's %u; drawn by %s; %s row, "
               "slot flags %u (still %u, flat %u); true frame copy %llu, held frame %llu\n", mark, kind, sub, mark & 0xFFu, cls, want,
               kind_drawer(kind, sub), (why & 1u) != 0 ? "a model's" : "an immediate", why >> 1 & 0xFFu, why >> 1 & 1u, why >> 2 & 1u,
               (unsigned long long)s_feedCopy.load(std::memory_order_relaxed), (unsigned long long)s_frames.load(std::memory_order_relaxed));
}

// (render1-vk118) the render worker: a layer 0 race row's mark and the class its slot took (`machine0`: machine 0's class in its block;
// render1-vk141 `why`: bit 0 a model's row, bits 1-8 its slot flags)
void mark_check_row(uint32_t mark, uint32_t cls, uint32_t machine0, uint32_t why) noexcept {
  const uint32_t kind = mark >> 8 & 0xFFu, m = mark & 0xFFu;
  if (kind == rt::TagBody || kind == rt::TagBurner || kind == 7u) {  // (7: AURORA_TAG_SHADOW)
    if (m >= 1 && m <= MostMachines) {
      s_rwMarked.fetch_add(1, std::memory_order_relaxed);
      if (cls != machine0 + m - 1)
        s_rwDisagree.fetch_add(1, std::memory_order_relaxed), name_row(mark, cls, machine0 + m - 1, why);
    } else if (kind == 7u && (mark >> 16 & 0xFFu) == 1u) {  // (the road decal: MARK_SHADOW_DECAL, sim_rules_picture.c)
      s_rwShadowNone.fetch_add(1, std::memory_order_relaxed);
    }
  } else if (kind == rt::TagHud && (mark >> 16 & 0xFFu) == 1u) {  // (a place icon: MARK_HUD_ICON, sim_rules_picture.c mark_icon)
    s_rwIcons.fetch_add(1, std::memory_order_relaxed);
    if (m < 1 || m > MostMachines)
      s_rwIconNone.fetch_add(1, std::memory_order_relaxed);
    else if (cls != machine0 - fzr::motion::Machine0 + fzr::motion::Icon0 + m - 1)
      s_rwDisagree.fetch_add(1, std::memory_order_relaxed), name_row(mark, cls, machine0 - fzr::motion::Machine0 + fzr::motion::Icon0 + m - 1, why);
  } else if (kind == 6u) {  // (AURORA_TAG_EFFECT)
    s_rwEffects.fetch_add(1, std::memory_order_relaxed);
    if (cls >= machine0 && cls < machine0 + MostMachines)
      s_rwEffectsMachine.fetch_add(1, std::memory_order_relaxed);
  }
}

void start() noexcept {
  const auto on = [](const char* name) {
    const char* v = std::getenv(name);
    return v != nullptr && v[0] == '1';
  };
  g_on = on("AURORA_REDRAW");
}

u32 screen_of(const float viewport[6]) noexcept {
  // (the game's split viewports start at the frame's left and top edges: a lower one starts below 16, a right one right of 16; a
  // quarter is at most 400 of the frame's 640 wide)
  const bool lower = viewport[1] >= 16.f, right = viewport[0] >= 16.f, quarter = viewport[2] <= 400.f;
  return (lower ? (quarter ? 2u : 1u) : 0u) + (right ? 1u : 0u);
}

// (render1-vk102, STAGE 2's cut: note_draw, the immediate draws' redraw notes and their join with the mark, is deleted with the
// immediate packets; the notes' builder below now holds what no draw notes: rule 7 gives the class from the game thread's mark)
void note_feed(u64 copy) noexcept {
  s_feedCopy.store(copy, std::memory_order_relaxed);
}
u64 feed_copy() noexcept { return s_feedCopy.load(std::memory_order_relaxed); }

// (render1-vk111: the notes' builder, s_building, is gone: no draw noted into it since stage 2; a frame's notes are its copy alone)
Notes take_notes() noexcept {
  Notes out;
  out.copy = s_feedCopy.load(std::memory_order_relaxed);
  return out;
}

void keep_vertices(Notes& notes, const u8* vertices, std::size_t size) noexcept {
  std::size_t total = 0;
  for (const Segment& s : notes.segments)
    total += static_cast<std::size_t>(s.count) * s.stride + 8;
  notes.bytes.clear();
  notes.bytes.reserve(total);
  for (Segment& s : notes.segments) {
    const std::size_t end = static_cast<std::size_t>(s.vertexAt) + static_cast<std::size_t>(s.count) * s.stride;
    const std::size_t from = s.vertexAt & ~3u, to = std::min<std::size_t>((end + 3) & ~std::size_t{3}, size);
    if (vertices == nullptr || end > size || to <= from) {
      s.alignedBytes = 0;
      continue;
    }
    s.alignedAt = static_cast<u32>(from);
    s.alignedBytes = static_cast<u32>(to - from);
    s.bytesAt = static_cast<u32>(notes.bytes.size());
    notes.bytes.resize(notes.bytes.size() + (to - from));
    gfx::copy_from_upload(notes.bytes.data() + s.bytesAt, vertices + from, to - from);
  }
}

void hold(Notes&& notes) noexcept {
  s_held = std::move(notes);
  s_heldAny = true;  // (STEP F, nogx6c: the frame before exists from now, noted or not)
  s_shown = -1;
  s_shownFrom = nullptr;
  s_classified = false;
  s_classifiedFor = nullptr;
  s_advanced = false;
  s_dirty.assign(s_held.segments.size(), false);
  s_splits += s_held.split;
}

void table_next(std::string path) noexcept { s_tablePath = std::move(path); }
void test_uncorrected(u32 texture) noexcept { s_testTexture = texture; }

namespace {
// What a picture's classes take besides its own matrices: each machine's own move in the true view (the camera's correction
// undone from its own), its rank icon's correction (the camera's, moved on as the machine's place is) and its move on the screen
// (what is drawn flat over it)
struct Corrections {
  std::array<Matrix, MostMachines> motion, icon;
  std::array<std::array<float, 2>, MostMachines> shift{};
};
void corrections(const Request& request, const Picture& picture, Corrections& out) noexcept {
  const Matrix unCamera = inverse(picture.camera);
  for (u32 i = 0; i < MostMachines; ++i) {
    out.motion[i] = mul(unCamera, picture.machine[i]);
    float at[3], moved[3], seen[3];
    apply(picture.machine[i], request.at[i].data(), at);
    apply(picture.camera, request.at[i].data(), seen);
    out.icon[i] = picture.camera;
    out.icon[i][3] += at[0] - seen[0];
    out.icon[i][7] += at[1] - seen[1];
    out.icon[i][11] += at[2] - seen[2];
    float x0, y0, x1, y1;
    std::memcpy(moved, at, sizeof moved);
    out.shift[i] = {0.f, 0.f};
    if (s_hasWorld && (request.machines & (1u << i)) &&
        on_screen(s_worldProj, request.at[i][0], request.at[i][1], request.at[i][2], &x0, &y0) &&
        on_screen(s_worldProj, moved[0], moved[1], moved[2], &x1, &y1))
      out.shift[i] = {x1 - x0, y1 - y0};
  }
}
// A projection (64 bytes, as the uniform holds it) taken to a picture by its class
void correct(float* p, int c, const Picture& picture, const Corrections& k) noexcept {
  if (c >= LayerMachine)
    times(p, picture.layerMachine[static_cast<u32>(c - LayerMachine)]);
  else if (c == LayerWorld)
    times(p, picture.layerCamera);
  else if (c >= Over)
    shifted(p, k.shift[c - Over][0], k.shift[c - Over][1]);
  else if (c >= Icon)
    times(p, k.icon[c - Icon]);
  else
    times(p, c == World || c == ByVertex ? picture.camera :
             c <= Flat                  ? picture.flat[static_cast<u32>(Flat - c)] :
             c <= Object                ? picture.object[static_cast<u32>(Object - c)] :
             c <= Host                  ? picture.host[static_cast<u32>(Host - c)] :
                                          picture.machine[static_cast<u32>(c)]);
}
// fzr's corrections table (fzr batch.hpp motion classes): each class's matrix as correct() takes a projection by it
// (clip = proj * m * view); a machine with no place, an object slot not told: the world's; a flat slot not told: as drawn
void class_table(const Request& request, const Picture& picture, const Corrections& k, float (*out)[16]) noexcept {
  const auto put = [&](uint32_t c, const Matrix& m) { std::memcpy(out[c], m.data(), 64); };
  put(fzr::motion::None, Picture::One);
  put(fzr::motion::World, picture.camera);
  for (u32 i = 0; i < MostMachines; ++i) {
    const bool placed = (request.machines & (1u << i)) != 0;
    put(fzr::motion::Machine0 + i, placed ? picture.machine[i] : picture.camera);
    put(fzr::motion::Icon0 + i, placed ? k.icon[i] : picture.camera);
    const bool layerPlaced = request.layer.on && (request.layer.machines & (1u << i)) != 0;
    put(fzr::motion::LayerMachine0 + i, layerPlaced ? picture.layerMachine[i] : picture.layerCamera);
  }
  for (u32 j = 0; j < HostKinds; ++j)
    put(fzr::motion::Host0 + j, picture.host[j]);
  for (u32 s = 0; s < FlatSlots; ++s)
    put(fzr::motion::Flat0 + s, s < request.flats ? picture.flat[s] : Picture::One);
  for (u32 s = 0; s < ObjectSlots; ++s)
    put(fzr::motion::Object0 + s, s < request.objects ? picture.object[s] : picture.camera);
  put(fzr::motion::LayerWorld, picture.layerCamera);
}
} // namespace

// A note's 3x4 matrix as a 4x4
Matrix four(const std::array<float, 12>& m) noexcept {
  return {m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], 0, 0, 0, 1};
}
// The GX projection as the uniform holds it (shader_info.cpp fill_uniform: the depth row for the host's depth range)
void uniform_proj(const std::array<float, 16>& gx, float out[16]) noexcept {
  std::memcpy(out, gx.data(), 64);
  for (int k = 0; k < 4; ++k)
    out[8 + k] = UseReversedZ ? -clip_depth_scale(gx[15]) * gx[8 + k] : clip_depth_scale(gx[15]) * gx[8 + k] + gx[12 + k];
}
// How far apart two placements of one model are (the true frame's motion picks a same-key draw's "before" by it): their
// translations. AURORA_REDRAW_APART_ROT=1 (OFF by default: it changes the shipped motion blur where it applies): the
// rotation breaks a tie (1e-3 x its L1 distance, at most ~0.008: it decides only between draws at one place). Without it two
// halves of one object at one translation with mirrored rotations (Multiplex, the scene worker's 17:38 finding) both take
// the first held draw, one half the other's rotation: a false motion, a smear.
float apart(const Matrix& a, const Matrix& b) noexcept {
  static const bool rotToo = [] {
    const char* v = std::getenv("AURORA_REDRAW_APART_ROT");
    return v != nullptr && v[0] == '1';
  }();
  const float place = std::fabs(a[3] - b[3]) + std::fabs(a[7] - b[7]) + std::fabs(a[11] - b[11]);
  if (!rotToo)
    return place;
  float rot = 0.f;
  for (const int i : {0, 1, 2, 4, 5, 6, 8, 9, 10})
    rot += std::fabs(a[i] - b[i]);
  return place + 1e-3f * rot;
}

void motion_true_frame(const Notes& fresh, u8* uniforms, std::size_t bytes, u8* also) noexcept {
  if (!gbuffer::kept())
    return;
  // STEP F (nogx6c): no frame before = no frame held yet (s_heldAny), not an empty held list: with every world draw the parts' own
  // the held notes are empty in every frame, and each true frame was a cut (no blur at all). With no notes the camera is not
  // known: the true frame's cut is the host's (GX_AURORA_POST_CUT) alone, its fields as below
  if (!s_heldAny) {
    mblur::note_true_frame(1.f, true);  // (no frame before: no motion)
    return;
  }
  gfx::stagelog::Scope t{"rd_gbmotion"};  // (rd_: every row kept, however short)
  // the picture shown last: the held frame's last picture between drawn, by its class's correction; none: the held frame itself.
  // AURORA_TEST_LOCKSTEP=1 (the picture checks, wincheck --exact): always the held frame itself, a field before, as with no picture
  // between: how many were drawn follows the clock (the GPU's pace), so the true picture's blur would too, and two runs of one build
  // would differ in every blurred frame
  static const bool trueOnly = [] {
    const char* v = std::getenv("AURORA_TEST_LOCKSTEP");
    return v != nullptr && v[0] == '1';
  }();
  const bool between = !trueOnly && s_shown >= 0 && s_shownFrom != nullptr && static_cast<std::size_t>(s_shown) < s_shownRequest.pictures.size() &&
                       s_classified && s_class.size() == s_held.notes.size();
  // (split screen: each screen's picture shown last and its corrections)
  static std::array<Corrections, MostScreens> s_k;
  static std::array<Picture, MostScreens> s_kPic;
  std::array<const Picture*, MostScreens> kPic{};
  if (between)
    screen_requests(s_shownRequest);
  if (between)
    for (u32 v = 0; v < std::clamp<u32>(s_shownRequest.screens, 1u, MostScreens); ++v) {
      kPic[v] = v == 0 ? &s_shownRequest.pictures[s_shown] : (screen_picture(s_shownRequest.pictures[s_shown], v, s_kPic[v]), &s_kPic[v]);
      corrections(screen_request(s_shownRequest, v), *kPic[v], s_k[v]);
    }
  // the held frame's draws by key
  std::vector<std::pair<u64, u32>> old;
  old.reserve(s_held.notes.size());
  for (u32 i = 0; i < s_held.notes.size(); ++i)
    if (s_held.notes[i].key != 0)
      old.emplace_back(s_held.notes[i].key, i);
  std::sort(old.begin(), old.end());
  const auto range = [&](u64 key) {
    return std::equal_range(old.begin(), old.end(), std::pair<u64, u32>{key, 0},
                            [](const auto& x, const auto& y) { return x.first < y.first; });
  };
  // the camera's move, from a draw of the world's own (its matrix the held frame's view: the course drawn from the origin), else
  // from the first draw met once in each frame: V_old * V_new^-1
  const Matrix camera{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const bool cameraKnown = false;
  // STEP F (nogx6i): the camera's move came from the view as the world's records had it (batch.cpp world_move), never a note's; with
  // no batch made (render1-vk111: that engine's frame take and upload are gone) it is not known
  // (nogx6h, a test: AURORA_TEST_CAMERA_LOG=COPY) the true frame of that copy (and the next): where the camera came from and each
  // fresh note's match, a line each (no clock; off: one load)
  static const u64 camLog = [] {
    const char* v = std::getenv("AURORA_TEST_CAMERA_LOG");
    return v != nullptr ? std::strtoull(v, nullptr, 10) : 0ull;
  }();
  if (camLog != 0 && (fresh.copy == camLog || fresh.copy == camLog + 1)) [[unlikely]] {
    const float tr = camera[0] + camera[5] + camera[10];
    std::fprintf(stderr, "[cam-log] copy %llu notes %zu held %zu cameraKnown %d trace %.6f t %.4f %.4f %.4f\n", (unsigned long long)fresh.copy,
                 fresh.notes.size(), s_held.notes.size(), cameraKnown ? 1 : 0, tr, camera[3], camera[7], camera[11]);
    for (std::size_t i = 0; i < fresh.notes.size() && i < 4000; ++i) {
      const Note& d = fresh.notes[i];
      const auto [from, to] = range(d.key);
      const int rk = d.recKind;
      std::fprintf(stderr, "[cam-log] copy %llu note %zu tag %08x layer %u persp %d vm %d key %d matches %d uni %u prevAt %u pos %u rk %d\n",
                   (unsigned long long)fresh.copy, i, d.tag, d.layer, d.perspective ? 1 : 0, d.vertexMatrices ? 1 : 0, d.key != 0 ? 1 : 0,
                   static_cast<int>(to - from), d.uniformOffset, d.prevAt, d.positions, rk);
    }
  }
  // the motion blur (mblur.hpp): the time this motion spans (from the picture shown last), and a cut when the camera turned
  // further than any camera follows in one picture
  {
    const float fields = between ? 1.f - s_shownRequest.pictures[s_shown].fraction : 1.f;
    const float trace = camera[0] + camera[5] + camera[10];
    mblur::note_true_frame(fields, cameraKnown && trace < 1.f + 2.f * mblur::CutCosine);
  }
  for (const Note& d : fresh.notes) {
    if (d.prevAt == 0 || d.prevAt + 64 > bytes || !d.perspective)
      continue;  // (flat draws: the HUD, text: no motion)
    const auto [from, to] = range(d.key);
    const Note* o = nullptr;
    if (to - from == 1) {
      o = &s_held.notes[from->second];
    } else if (to - from > 1 && to - from <= 16 && cameraKnown) {
      // the same model in several places: the one where this one stood, had it stood (a few only: the Garage's thumbnails
      // drew hundreds of one key, and the search of each against all of them took the render worker tens of ms a frame;
      // more than 16 move as the world does, below)
      const Matrix expect = mul(camera, four(d.mtx));
      float best = 1e30f;
      for (auto it = from; it != to; ++it)
        if (const float a = apart(four(s_held.notes[it->second].mtx), expect); a < best)
          best = a, o = &s_held.notes[it->second];
    }
    float p[16];
    if (o != nullptr && o->perspective) {
      uniform_proj(o->proj, p);
      if (between) {
        const int c = s_class[static_cast<std::size_t>(o - s_held.notes.data())];
        if (const u32 v = screen_in(*o, s_shownRequest); c != None)
          correct(p, c, *kPic[v], s_k[v]);
      }
      times(p, mul(four(o->mtx), inverse(four(d.mtx))));
    } else if (false) {
      // STEP F (nogx6i): a draw with no "before" (an effect, a spark, an arc built anew each frame) has no motion of its own: the
      // engine's one rule (batch.cpp core_upload: a key not seen in the frame before: no motion), now that the camera is the
      // view's. Moving it "as the world" gave the effects that follow a machine (the arcs on the main menu page, Loop Cross's
      // boost streaks) the camera's whole travel (pagesA 450 3.6% -> 7.5%, Loop Cross 300 0.57%, 450 1.2% against the GX path,
      // whose camera was a HUD-marked span standing still with the view: no motion either). Its block keeps its own projection.
      // a draw new this frame (an effect, a spark): as the world moves
      uniform_proj(d.proj, p);
      if (between)
        times(p, s_shownRequest.pictures[s_shown].camera);
      times(p, camera);
    } else {
      continue;
    }
    std::memcpy(uniforms + d.prevAt, p, sizeof p);
    if (also != nullptr)
      std::memcpy(also + d.prevAt, p, sizeof p);
  }
  // (nogx6j, a test: AURORA_TEST_NOTE_PAINT=1, off by default) every noted draw's "before" replaced by its own projection shifted
  // so that its velocity in pixels (AURORA_MBLUR_SHOW=5, at 2560x1440; the target holds at most ~56 px, signs as the projection
  // gives them: read the sizes) says who it is: |x| = 3 x its mark's kind (1-14), |y| = 8 x (its record kind: 0 -> 0, 2 -> 1,
  // else 2) + 2 x its matches in the frame before (at most 3). The engine's slots with no "before" are painted |y| ~30, x 0
  // (batch.cpp). A pixel nobody painted keeps its own velocity. Pictures only; nothing else read or written
  static const bool paint = [] {
    const char* v = std::getenv("AURORA_TEST_NOTE_PAINT");
    return v != nullptr && v[0] == '1';
  }();
  if (paint) [[unlikely]]
    for (const Note& d : fresh.notes) {
      if (d.prevAt == 0 || d.prevAt + 64 > bytes)
        continue;
      const auto [from, to] = range(d.key);
      const float vx = 3.f * static_cast<float>(rt::tag_kind(d.tag) & 15u);
      const float vy = 8.f * static_cast<float>(d.recKind == 0 ? 0 : d.recKind == 2 ? 1 : 2) +
                       2.f * static_cast<float>(std::min<std::ptrdiff_t>(to - from, 3));
      const float sx = 2.f * vx / 2560.f, sy = -2.f * vy / 1440.f;
      std::array<float, 16> q = d.proj;
      for (int c = 0; c < 4; ++c)
        q[c] += sx * d.proj[12 + c], q[4 + c] += sy * d.proj[12 + c];
      float p[16];
      uniform_proj(q, p);
      std::memcpy(uniforms + d.prevAt, p, sizeof p);
      if (also != nullptr)
        std::memcpy(also + d.prevAt, p, sizeof p);
    }
}

bool draw_picture(const Request& request, std::size_t index) {
  if (index >= request.pictures.size())
    return false;
  struct CostPicture {  // (AURORA_REDRAW_COST: this picture's stretches summed; ends after rd_picture's own)
    CostPicture() noexcept { gfx::stagelog::cost::picture_begin(); }
    ~CostPicture() { gfx::stagelog::cost::picture_end(); }
  } costPicture;
  gfx::stagelog::Scope pictureTime{"rd_picture"};
  if (!s_classified || s_classifiedFor != &request) {
    gfx::stagelog::Scope t{"rd_classify"};
    classify(request, !s_advanced);
    s_advanced = true;
    s_classified = true;
    s_classifiedFor = &request;
    if (!s_tablePath.empty()) {
      write_table(request, std::move(s_tablePath));
      s_tablePath.clear();
    }
  }
  const Picture& picture = request.pictures[index];
#if defined(AURORA_RT_LIVE)  // (the live pass is built where there is Direct3D 12 only: cmake/aurora_gx.cmake)
  if (rt::g_live)
    rt::live::between_set(request, index);
#endif
  // Versus's split screen (decision 47): each screen's picture and corrections (screen 0's the request's own; one screen: only it)
  const u32 screens = std::clamp<u32>(request.screens, 1u, MostScreens);
  screen_requests(request);  // (the screens' views and places of this request: another's may have been made since its classify)
  static std::array<Picture, MostScreens> s_pic, s_picBefore;  // (screens 1 to 3; the render worker alone)
  static std::array<Corrections, MostScreens> s_now, s_before;
  static std::array<std::array<Matrix, MostMachines>, MostScreens> s_motions;
  std::array<const Picture*, MostScreens> pic{}, picBefore{};
  for (u32 v = 0; v < screens; ++v) {
    pic[v] = v == 0 ? &picture : (screen_picture(picture, v, s_pic[v]), &s_pic[v]);
    corrections(screen_request(request, v), *pic[v], s_now[v]);
    s_motions[v] = s_now[v].motion;
    if (index > 0) {
      picBefore[v] = v == 0 ? &request.pictures[index - 1] : (screen_picture(request.pictures[index - 1], v, s_picBefore[v]), &s_picBefore[v]);
      if (gbuffer::kept())
        corrections(screen_request(request, v), *picBefore[v], s_before[v]);  // AURORA_GBUF: the picture shown before this one
    }
  }
  const Corrections& now = s_now[0];
  // (nogxE2, the mark check) this picture's places of the machine marks' things onto their tracks
  if (&request == s_mkFor && s_hasWorld) {
    s_mkPictures.fetch_add(1, std::memory_order_relaxed);
    mk_push(request, &picture.machine, static_cast<double>(s_mkHeld) + picture.fraction, true);
  }
  {
    gfx::stagelog::Scope t{"rd_vertices"};
    move_vertices(request, s_motions.data());
  }
  // the motion blur (mblur.hpp): this picture's motion spans the time from the picture before it (the true one for the first)
  mblur::note_between(picture.fraction - (index > 0 ? request.pictures[index - 1].fraction : 0.f));
  sload::note_between(&picture, request.machines);  // (the scene load's task in this picture: the anchor moved as its machine)
  const bool drawn = gfx::redraw_held([&](u8* uniforms, std::size_t bytes) {
    s_bytes = bytes;
    for (std::size_t k = 0; k < s_held.notes.size(); ++k) {
      const int c = s_class[k];
      if (c == None) {
        // (not moved: no motion; the held copy has the true picture's)
        const Note& d = s_held.notes[k];
        if (d.prevAt != 0 && d.prevAt + 64 <= bytes && d.projAt + 64 <= bytes)
          std::memcpy(uniforms + d.prevAt, uniforms + d.projAt, 64);
        continue;
      }
      const Note& d = s_held.notes[k];
      if (d.projAt + 64 > bytes || (s_testTexture > 1 && d.texture == s_testTexture))
        continue;
      float* p = reinterpret_cast<float*>(uniforms + d.projAt);
      const u32 v = screen_in(d, request);
      if (d.prevAt != 0 && d.prevAt + 64 <= bytes) {
        // AURORA_GBUF: the projection of the picture shown before: the true picture's (as held) for the first, else the one before's
        float* q = reinterpret_cast<float*>(uniforms + d.prevAt);
        std::memcpy(q, p, 64);
        if (index > 0)
          correct(q, c, *picBefore[v], s_before[v]);
      }
      correct(p, c, *pic[v], s_now[v]);
    }
    // fzr's batches (batch.hpp): the picture's corrections table and the one shown before it (the true picture's for the first)
    if (fzr::core_wants_pictures()) {
      // (the classes of the screens' blocks bound, fzr::core_blocks: one in a one-screen race; a block of a screen the request
      // did not tell takes screen 0's)
      static std::vector<std::array<float, 16>> cur(fzr::motion::Table), was(fzr::motion::Table);
      constexpr u32 n = fzr::motion::Count;
      const u32 blocks = std::min<u32>(fzr::core_blocks(), MostScreens);
      for (u32 v = 0; v < blocks; ++v) {
        if (v >= screens) {
          std::copy_n(cur.begin(), n, cur.begin() + v * n);
          continue;
        }
        class_table(screen_request(request, v), *pic[v], s_now[v], reinterpret_cast<float(*)[16]>(cur[v * n].data()));
      }
      if (index > 0) {
        for (u32 v = 0; v < blocks; ++v) {
          if (v >= screens) {
            std::copy_n(was.begin(), n, was.begin() + v * n);
            continue;
          }
          Corrections k;
          corrections(screen_request(request, v), *picBefore[v], k);
          class_table(screen_request(request, v), *picBefore[v], k, reinterpret_cast<float(*)[16]>(was[v * n].data()));
        }
      } else {
        for (u32 c = 0; c < blocks * n; ++c)
          std::memcpy(was[c].data(), Picture::One.data(), 64);
      }
      fzr::core_picture(reinterpret_cast<const float(*)[16]>(cur.data()), reinterpret_cast<const float(*)[16]>(was.data()),
                        static_cast<uint32_t>(index), picture.fraction);
    }
  });
  sload::note_between(nullptr, 0);
  if (drawn) {
    ++s_pictures;
    if (gbuffer::kept()) {  // (the picture the next true frame's motion is from)
      if (s_shownFrom != &request) {
        s_shownRequest = request;
        s_shownFrom = &request;
      }
      s_shown = static_cast<int>(index);
    }
  }
  return drawn;
}


Counts counts() noexcept {
  Counts c;
  c.pictures = s_pictures.load(), c.world = s_world.load(), c.machine = s_machine.load(), c.whole = s_whole.load(), c.icon = s_icon.load();
  c.flat = s_flat.load(), c.offscreen = s_offscreen.load(), c.splits = s_splits.load(), c.frames = s_frames.load();
  c.uniformBytes = s_bytes.load(), c.byVertex = s_byVertex.load(), c.unreadable = s_unreadable.load(), c.moved = s_moved.load();
  c.over = s_over.load(), c.written = s_written.load(), c.stood = s_stood.load();
  c.tagged = s_tagged.load(), c.tagSame = s_tagSame.load(), c.tagOther = s_tagOther.load(), c.tagNone = c.tagged - c.tagSame - c.tagOther;
  c.host = s_host.load(), c.hostUnmarked = s_hostUnmarked.load(), c.objects = s_objects.load();
  c.flats = s_flats.load();
  return c;
}
} // namespace aurora::gx::redraw
