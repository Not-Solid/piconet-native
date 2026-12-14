// app_minimap.inc (included at the end of app_core.cpp: the core's types, its float rules): our course map drawn over a
// race, the host's half of the core's decision (port/core fzgx/minimap.h; Host::MinimapCourseLoaded, Host::ShowMinimap;
// port/native/app/README.md "The course map").
//
// The recomp drew it in port/moderngekko (minimap.cpp, minimap_draw.cpp: what 0.6.5 shipped); this is that design on
// native's own drawing, menu_gx (port/native/menu/menu_gx.h: through the overlay hook, straight to the GPU, never the
// game's FIFO; images in program memory since native/hostdraw, never a game heap):
//   - The place: the recomp's Place to the pixel (in the game's map corner, 0.23 of the picture's height across, clear
//     of the speed figure), in the picture's own pixels, then onto the EFB (whose pixels are not square at 16:9).
//   - The road: the recomp's coverage (Fill, Silhouette: every triangle of the core's road filled at 4x4 samples a
//     pixel, the start mark over it), painted as the recomp's Paint (white at 187 of 255, the mark in its yellow,
//     opaque) into one RGBA8 image the size of the square in the frame buffer's pixels, drawn as one quad a frame.
//     Made once a course and size on a thread of its own (a few milliseconds: never on the game's thread). The view
//     is always the game's own: the recomp's C-stick turn and tilt of the map is not here (the owner, 2026-11-17: the
//     C-stick does nothing in a race).
//   - The turn (the fork's owner, 2026-12-13: "the minimap should turn with the way driven, up always ahead"): the
//     road's picture and every dot are turned about the square's middle so that your dot's way is up (Draw).
//   - The dots: the recomp's sizes (a racer 0.011 of the square, you and the leader 0.0175, a dark rim 0.005 at 0.85,
//     your white ring) in the core's order, each one textured quad (a disc image made at the dot's size in the frame
//     buffer's pixels, its fill white and its rim black, times the machine's colour: one draw for all the small dots,
//     one for the big ones, one for your ring). A mode's map_char over a dot as the recomp's: the crown a polygon, a
//     character in the menu's display face.
//   - The fade: in and out with the HUD over 120 ms, ease-out (the recomp's overlay.h Eased); times the HUD's opacity (app_hud.h).
//   - High refresh: drawn at each true frame in the menu's view mark 0 (fixed to the view, menu.h MENU_MARK), so every
//     picture between shows it where the true picture has it; the dots move at the game's 60, as the recomp's did (its
//     DrawMinimap drew the core's last dots before every present).
// Picture only: nothing here reads or writes the game (the core read it); the drawing is the menu's overlay's
// (menu.c menu_overlay, through menu_race_overlay: app_menu.c).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "fzgx/minimap.h"
#include "../menu/menu_gx.h"

extern "C" {
APP_PROGRAM_ABI uint32_t menu_gx_efb_width(void);   // menu_internal.h
APP_PROGRAM_ABI uint32_t menu_gx_efb_height(void);
APP_PROGRAM_ABI float app_picture_shape(void);      // app_main.c: the picture's shape (the screen option)
APP_PROGRAM_ABI int app_frames_on_clock(void);      // app_main.c: frames on the host's clock (not lockstep, --no-pace)
APP_PROGRAM_ABI float app_hud_opacity(void);       // app_hud.c: the game's HUD's opacity (a scene load's fade): the map is the HUD's
APP_PROGRAM_ABI int app_mirror_on(void);           // app_mirror.h: Mirror mode (the map swapped left and right with the world)
// menu_2d.h (menu_garage_ui.c): the menu's flat drawing in 1080ths, for a map_char's character
APP_PROGRAM_ABI float m2_frame(float aspect, uint32_t picture_width);
APP_PROGRAM_ABI void m2_tx(float x, float y, int face, const char* s, float size, int align, uint32_t rgba);
APP_PROGRAM_ABI void m2_group(float x0, float f, float a);
extern int app_window_width, app_window_height;     // app_window.c
}

namespace minimap_host
{
namespace mm = fzgx::minimap;
using fzgx::u32;
using fzgx::u8;

// The recomp's numbers (port/moderngekko/src/minimap_draw.h, .cpp; overlay.h)
constexpr float SPEED_TOP = 424.0f / 480.0f;  // the speed figure's box's top, a share of the picture's height
constexpr float SPEED_GAP = 0.04f;            // kept clear between the map and it
constexpr u32 ROAD = 0xFFFFFF;                // the game's map: white at 187 of 255
constexpr float ROAD_OPACITY = 187.0f / 255.0f;
constexpr int SAMPLES = 4;
constexpr float DOT = 0.011f, BIG_DOT = 0.0175f, EDGE = 0.005f, RIM_OPACITY = 0.85f;
constexpr float MOTION = 0.120f;              // overlay.h Eased: the HUD's fade
constexpr int MENU_DISPLAY_FACE = 0;          // menu_internal.h MENU_DISPLAY

// A box in some pixels
struct Box
{
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

// overlay.h EaseOut: a cubic bezier (0.2, 0.8) (0.2, 1)
float EaseOut(float p)
{
  p = std::clamp(p, 0.0f, 1.0f);
  const auto bezier = [](float t, float a, float b) {
    const float u = 1 - t;
    return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
  };
  float lo = 0, hi = 1, t = p;
  for (int i = 0; i < 20; ++i)
  {
    t = (lo + hi) / 2;
    (bezier(t, 0.2f, 0.2f) < p ? lo : hi) = t;
  }
  return bezier(t, 0.8f, 1.0f);
}

// minimap_draw.cpp Place: the square in the picture (its pixels)
Box Place(const Box& picture)
{
  const float w = picture.x1 - picture.x0, h = picture.y1 - picture.y0;
  // Piconet TV's map (--tv-map game): the top right, where the overlay's race page keeps it free (its ?map=game: x 1596
  // to 1896, y 24 to 324 of 1920 x 1080), clear of the followed racer's card at the bottom right
  if (app_tv_map())
  {
    const float side = std::round(h * 300.0f / 1080.0f), edge = std::round(h * 24.0f / 1080.0f);
    return {picture.x1 - edge - side, picture.y0 + edge, picture.x1 - edge, picture.y0 + edge + side};
  }
  const float side = std::round(std::min(0.23f * h, 0.20f * w));
  const float cx = picture.x1 - std::max(0.19f * h, side / 2 + 0.02f * w);
  const float lowest = picture.y0 + (SPEED_TOP - SPEED_GAP) * h;  // the square's bottom at most here
  const float cy = std::min(picture.y0 + 0.71f * h, lowest - side / 2);
  const float x0 = std::round(cx - side / 2), y0 = std::floor(cy - side / 2);
  return {x0, y0, x0 + side, y0 + side};
}

// minimap_draw.cpp Fill: every sample whose middle lies in triangle a-b-c (in samples) set to `value`
struct P2
{
  float x, y;
};
void Fill(std::vector<u8>& samples, int across, int down, P2 a, P2 b, P2 c, u8 value)
{
  if (a.y > b.y)
    std::swap(a, b);
  if (b.y > c.y)
    std::swap(b, c);
  if (a.y > b.y)
    std::swap(a, b);
  if (!(c.y - a.y > 1e-6f))
    return;
  const float long_slope = (c.x - a.x) / (c.y - a.y);
  const float top_slope = b.y - a.y > 1e-6f ? (b.x - a.x) / (b.y - a.y) : 0;
  const float bottom_slope = c.y - b.y > 1e-6f ? (c.x - b.x) / (c.y - b.y) : 0;
  const int y0 = std::max(0, static_cast<int>(std::ceil(a.y - 0.5f)));
  const int y1 = std::min(down - 1, static_cast<int>(std::floor(c.y - 0.5f)));
  for (int y = y0; y <= y1; ++y)
  {
    const float cy = y + 0.5f;
    const float x_long = a.x + (cy - a.y) * long_slope;
    const float x_short = cy < b.y ? a.x + (cy - a.y) * top_slope : b.x + (cy - b.y) * bottom_slope;
    const int x0 = std::max(0, static_cast<int>(std::ceil(std::min(x_long, x_short) - 0.5f)));
    const int x1 = std::min(across - 1, static_cast<int>(std::floor(std::max(x_long, x_short) - 0.5f)));
    if (x0 <= x1)
      std::memset(&samples[std::size_t(y) * across + x0], value, std::size_t(x1 - x0 + 1));
  }
}

// minimap_draw.cpp Silhouette, `w` by `h` pixels (the square in the frame buffer's pixels, which are not square at
// 16:9): the road's triangles at `points` filled 1, the mark's at `mark` 2 over them, then each pixel's share of each
// as RGBA, straight alpha (Paint: the road in its colour at its opacity, the mark over it opaque)
std::vector<u8> Picture(const fzgx::MinimapCourse& course, const std::vector<float>& points, const std::vector<float>& mark,
                        int w, int h, int samples)
{
  std::vector<u8> rgba(std::size_t(w) * h * 4, 0);
  if (w <= 0 || h <= 0 || samples <= 0)
    return rgba;
  const int across = w * samples, down = h * samples;
  std::vector<u8> sampled(std::size_t(across) * down, 0);
  const float hx = across / 2.0f, hy = down / 2.0f;
  const auto fill = [&](const std::vector<u32>& triangles, const std::vector<float>& corners, u8 value) {
    const std::size_t count = corners.size() / 2;
    const auto corner = [&](u32 i) { return P2{hx + corners[std::size_t{i} * 2] * hx, hy - corners[std::size_t{i} * 2 + 1] * hy}; };
    for (std::size_t t = 0; t + 2 < triangles.size(); t += 3)
    {
      const u32* c = &triangles[t];
      if (c[0] >= count || c[1] >= count || c[2] >= count)
        continue;
      const P2 p[3] = {corner(c[0]), corner(c[1]), corner(c[2])};
      if (std::isfinite(p[0].x) && std::isfinite(p[1].x) && std::isfinite(p[2].x))  // (none: behind the eye)
        Fill(sampled, across, down, p[0], p[1], p[2], value);
    }
  };
  fill(course.triangles, points, 1);
  fill(course.mark_triangles, mark, 2);
  const int whole = samples * samples;
  const u32 mark_colour = course.mark_colour;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      int road = 0, marked = 0;
      for (int v = 0; v < samples; ++v)
      {
        const u8* row = &sampled[std::size_t(y * samples + v) * across + std::size_t(x) * samples];
        for (int u = 0; u < samples; ++u)
          road += row[u] == 1, marked += row[u] == 2;
      }
      if (road == 0 && marked == 0)
        continue;
      const float m = static_cast<float>(marked) / whole, r = static_cast<float>(road) / whole * ROAD_OPACITY, a = m + r;
      u8* p = &rgba[(std::size_t(y) * w + x) * 4];
      for (int k = 0; k < 3; ++k)
      {
        const int shift = 16 - 8 * k;
        p[k] = static_cast<u8>(std::lround(((mark_colour >> shift & 0xFF) * m + (ROAD >> shift & 0xFF) * r) / a));
      }
      p[3] = static_cast<u8>(std::lround(std::min(a, 1.0f) * 255));
    }
  return rgba;
}

// minimap_draw.cpp CoverageAt: the picture at the game's view, scaled to fit the square (`scale`: road and mark together)
std::vector<u8> PictureAt(const fzgx::MinimapCourse& course, int w, int h, int samples, float* scale)
{
  std::vector<float> road = course.points;
  std::vector<float> mark = course.mark;
  std::vector<float> all(road);
  all.insert(all.end(), mark.begin(), mark.end());
  *scale = mm::FitScale(all);
  if (*scale != 1)
  {
    for (float& v : road)
      v *= *scale;
    for (float& v : mark)
      v *= *scale;
  }
  return Picture(course, road, mark, w, h, samples);
}

// A disc's picture, `w` by `h` pixels across its whole width and height (an ellipse in pixels, a circle on the
// screen): white to `fill` of its radius, black (RIM_OPACITY) out to the edge, the edge anti-aliased (4x4 samples);
// `ring`: white from `fill` to the edge, nothing inside (your ring)
std::vector<u8> Disc(int w, int h, float fill, bool ring)
{
  std::vector<u8> rgba(std::size_t(w) * h * 4, 0);
  constexpr int S = 4;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      int in_fill = 0, in_rim = 0;
      for (int v = 0; v < S; ++v)
        for (int u = 0; u < S; ++u)
        {
          const float dx = ((x + (u + 0.5f) / S) / w - 0.5f) * 2, dy = ((y + (v + 0.5f) / S) / h - 0.5f) * 2;
          const float d = std::sqrt(dx * dx + dy * dy);
          if (d > 1)
            continue;
          if (d <= fill)
            ++in_fill;
          else
            ++in_rim;
        }
      u8* p = &rgba[(std::size_t(y) * w + x) * 4];
      const float f = static_cast<float>(in_fill) / (S * S), r = static_cast<float>(in_rim) / (S * S);
      if (ring)
      {
        p[0] = p[1] = p[2] = 255;
        p[3] = static_cast<u8>(std::lround(r * 255));
        continue;
      }
      const float a = f + r * RIM_OPACITY;
      const u8 grey = static_cast<u8>(a > 0 ? std::lround(f / a * 255) : 0);  // (straight alpha: white over black)
      p[0] = p[1] = p[2] = grey;
      p[3] = static_cast<u8>(std::lround(std::min(a, 1.0f) * 255));
    }
  return rgba;
}

// An image of ours (program memory), made again when its size changes
struct Image
{
  menu_gx_image id = 0;
  int w = 0, h = 0;
  bool Ensure(int want_w, int want_h)
  {
    if (id && w == want_w && h == want_h)
      return false;
    if (id)
      menu_gx_image_free(id);
    id = want_w > 0 && want_h > 0 ? menu_gx_image_new(want_w, want_h, MENU_GX_RGBA8, 0) : 0;
    w = id ? want_w : 0, h = id ? want_h : 0;
    return id != 0;
  }
  void Write(const std::vector<u8>& rgba)
  {
    if (id && rgba.size() == std::size_t(w) * h * 4)
      menu_gx_image_write(id, 0, 0, w, h, rgba.data(), w * 4);
  }
};

// The road's still picture (4x4), made on a thread of its own: asked with a course and a size, taken when done
struct Job
{
  std::shared_ptr<const fzgx::MinimapCourse> course;
  int w = 0, h = 0;
  std::vector<u8> rgba;
  float scale = 1;
  double ms = 0;
  std::atomic<bool> done{false};
};

struct Map
{
  std::mutex lock;
  std::shared_ptr<const fzgx::MinimapCourse> course;  // the road (none: no map)
  fzgx::MinimapShow shown;                            // the dots as the core last told them
  bool on = false;                                    // ... and whether it shows
};
Map s_map;

// The drawing's own (the game's thread, in the overlay)
struct Drawing
{
  std::shared_ptr<const fzgx::MinimapCourse> course_seen;  // the road the fade and the turn are of
  double now = 0;               // the map's clock (seconds)
  float fade_from = 0, fade_to = 0;
  double fade_since = 0;
  // the road's picture: the course and size its pixels are at, and the fit they were drawn at
  Image road;
  std::shared_ptr<const fzgx::MinimapCourse> road_course;
  float road_scale = 1;
  std::shared_ptr<Job> job;     // the still picture being made
  // the dots' pictures, at their sizes
  Image small, big, ring;
  int small_px[2] = {}, big_px[2] = {}, ring_px[2] = {};
  // for the log
  u32 frames = 0;
  double draw_ms = 0, draw_most = 0;  // the drawing's own time on the game thread (its calls to menu_gx included)
  bool told_char = false;
  // the map turned so that the way the followed machine moves is up (the owner, 2026-12-13): the turn drawn, the
  // turn it eases to, and that machine's dot at the drawing before
  float turn = 0, turn_to = 0;
  bool you_seen = false;
  float you_x = 0, you_y = 0;
  double turn_at = 0;
};
Drawing s_d;

void Course(const fzgx::MinimapCourse& course)
{
  auto copy = course.course != 0 ? std::make_shared<const fzgx::MinimapCourse>(course) : nullptr;
  GameLock hold(s_map.lock, "the course map's lock");
  s_map.course = std::move(copy);
  s_map.on = false;
}

void Show(const fzgx::MinimapShow& show)
{
  GameLock hold(s_map.lock, "the course map's lock");
  if (show.on || !s_map.on)
    s_map.shown = show;  // (hidden, the dots stay where they were while it fades)
  s_map.on = show.on;
}

// The race is over (app_core_race_end): nothing shows until the next race's road
void Clear()
{
  GameLock hold(s_map.lock, "the course map's lock");
  s_map.course.reset();
  s_map.on = false;
}

double Seconds()
{
  using Clock = std::chrono::steady_clock;
  static const Clock::time_point start = Clock::now();
  return std::chrono::duration<double>(Clock::now() - start).count();
}

// The map's clock for this drawing: the host's, or a field a drawing when the frames are not on the host's clock
// (lockstep, --no-pace: two runs alike draw alike, as the menu's clock)
void Tick()
{
  s_d.now = app_frames_on_clock() ? Seconds() : s_d.now + 1001.0 / 60000.0;
}

float Fade(bool on)
{
  const auto at = [](double now) {
    const float p = static_cast<float>((now - s_d.fade_since) / MOTION);
    return s_d.fade_from + (s_d.fade_to - s_d.fade_from) * EaseOut(p);
  };
  const float target = on ? 1.0f : 0.0f;
  if (target != s_d.fade_to)
  {
    s_d.fade_from = at(s_d.now);
    s_d.fade_to = target;
    s_d.fade_since = s_d.now;
  }
  return at(s_d.now);
}

// The picture's box in its own pixels, the EFB's pixels for one of them, and the frame buffer's
struct Space
{
  Box picture;          // the picture, its pixels (0, 0 to across, down)
  float ex = 1, ey = 1; // EFB pixels a picture pixel, across and down
  float fx = 1, fy = 1; // frame buffer pixels a picture pixel (what an image of ours is made at)
};
Space SpaceNow()
{
  Space s;
  const float efb_w = static_cast<float>(menu_gx_efb_width()), efb_h = static_cast<float>(menu_gx_efb_height());
  const float shape = app_picture_shape();
  // the window's picture at the game's shape (the bars left out: app_menu.c picture_across); without a window the
  // frame buffer at the render scale 2 (gfx_aurora.c), as m2_frame takes it
  float across = 0, down = 0;
  if (app_window_width > 0 && app_window_height > 0)
  {
    across = std::min(static_cast<float>(app_window_width), std::floor(app_window_height * shape + 0.5f));
    down = across / shape;
    s.fx = s.fy = 1;
  }
  else
  {
    across = 2 * efb_w, down = across / shape;
    s.fx = 2 * efb_w / across, s.fy = 2 * efb_h / down;
  }
  s.picture = {0, 0, across, down};
  s.ex = efb_w / across, s.ey = efb_h / down;
  return s;
}

// The road's picture for this frame: the still one (4x4, from the thread)
void RoadFor(const std::shared_ptr<const fzgx::MinimapCourse>& course, int w, int h)
{
  const bool sized = s_d.road.w == w && s_d.road.h == h;
  if (sized && s_d.road_course == course)
    return;
  // the still picture: taken when the thread is done, asked when none is under way for this course and size
  if (s_d.job && s_d.job->done.load(std::memory_order_acquire))
  {
    const std::shared_ptr<Job> job = std::move(s_d.job);
    if (job->course == course && job->w == w && job->h == h)
    {
      s_d.road.Ensure(w, h);
      s_d.road.Write(job->rgba);
      s_d.road_course = course, s_d.road_scale = job->scale;
      std::fprintf(stderr, "piconet-native: course map: course %u's road, %dx%d pixels, made in %.1f ms (its own thread)\n",
                   course->course, w, h, job->ms);
      return;
    }
  }
  if (!s_d.job)
  {
    auto job = std::make_shared<Job>();
    job->course = course, job->w = w, job->h = h;
    s_d.job = job;
    std::thread([job] {
      const double t0 = Seconds();
      job->rgba = PictureAt(*job->course, job->w, job->h, SAMPLES, &job->scale);
      job->ms = (Seconds() - t0) * 1e3;
      job->done.store(true, std::memory_order_release);
    }).detach();
  }
}

// A dot's picture at `r` picture pixels across its radius (its rim included), in the frame buffer's pixels
void DotPicture(Image& im, int (&px)[2], const Space& s, float r, float fill, bool ring)
{
  const int w = std::max(4, static_cast<int>(std::ceil(2 * r * s.fx)) + 2), h = std::max(4, static_cast<int>(std::ceil(2 * r * s.fy)) + 2);
  if (im.id && px[0] == w && px[1] == h)
    return;
  // (one pixel of nothing round it: the disc fills w - 2 by h - 2)
  std::vector<u8> inner = Disc(w - 2, h - 2, fill, ring), rgba(std::size_t(w) * h * 4, 0);
  for (int y = 0; y < h - 2; ++y)
    std::memcpy(&rgba[(std::size_t(y + 1) * w + 1) * 4], &inner[std::size_t(y) * (w - 2) * 4], std::size_t(w - 2) * 4);
  im.Ensure(w, h);
  im.Write(rgba);
  px[0] = w, px[1] = h;
}

u32 Rgba(u32 rgb, float alpha)
{
  return rgb << 8 | static_cast<u32>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255));
}

// The quads of one dot picture, each centred on a point (picture pixels), in EFB pixels
struct Quads
{
  std::vector<menu_gx_vert> v;
  void Add(const Space& s, const Image& im, float x, float y, u32 rgba)
  {
    // the picture's pixels laid one to one on the frame buffer's (its border included)
    const float hw = im.w / (2 * s.fx), hh = im.h / (2 * s.fy);
    const float x0 = (x - hw) * s.ex, x1 = (x + hw) * s.ex, y0 = (y - hh) * s.ey, y1 = (y + hh) * s.ey;
    v.push_back({x0, y0, -0.5f, rgba, 0, 0});
    v.push_back({x1, y0, -0.5f, rgba, 1, 0});
    v.push_back({x1, y1, -0.5f, rgba, 1, 1});
    v.push_back({x0, y1, -0.5f, rgba, 0, 1});
  }
  void Draw(const Image& im)
  {
    if (!v.empty() && im.id)
      menu_gx_draw(MENU_GX_QUADS, v.data(), static_cast<int>(v.size()), im.id);
  }
};

// The crown (minimap_draw.cpp DrawSymbol's): x -1 to 1, y -0.75 (top) to 0.55 (base), in size / 2; as triangles
void Crown(const Space& s, float px, float py, float size, u32 rgba)
{
  static constexpr float C[8][2] = {{-1.0f, 0.55f}, {-1.0f, -0.55f}, {-0.5f, 0.0f}, {0.0f, -0.75f},
                                    {0.5f, 0.0f},   {1.0f, -0.55f},  {1.0f, 0.55f}, {0.0f, 0.55f}};
  // the band (0 2 4 6 7 below the points' feet) and the three points
  static constexpr int T[][3] = {{0, 2, 4}, {0, 4, 6}, {0, 1, 2}, {2, 3, 4}, {4, 5, 6}};
  menu_gx_vert v[std::size(T) * 3];
  int n = 0;
  for (const auto& t : T)
    for (int k : t)
      v[n++] = {(px + C[k][0] * size / 2) * s.ex, (py + C[k][1] * size / 2) * s.ey, -0.5f, rgba, 0, 0};
  menu_gx_draw(MENU_GX_TRIANGLES, v, n, 0);
}

// The map, between menu_gx_begin and menu_gx_end: 1 drawn (or fading), 0 nothing
int Draw(int ask_only)
{
  std::shared_ptr<const fzgx::MinimapCourse> course;
  fzgx::MinimapShow show;
  bool on;
  {
    GameLock hold(s_map.lock, "the course map's lock");
    course = s_map.course;
    show = s_map.shown;
    on = s_map.on;
  }
  if (course != s_d.course_seen)  // (a new race's road: nothing of the last race's fade or turn carries over)
  {
    s_d.course_seen = course;
    s_d.fade_from = s_d.fade_to = 0;
    s_d.turn = s_d.turn_to = 0;
    s_d.you_seen = false;
  }
  if (ask_only)
    return course && (on || s_d.fade_to > 0 || s_d.fade_from > 0.004f) ? 1 : 0;
  Tick();
  // (render1-vk144: and the game's HUD's opacity, the scene load's fade: the map is part of the HUD, drawn after the HUD's end)
  const float alpha = Fade(on && course && show.course == course->course) * app_hud_opacity();
  if (!course || alpha <= 0.004f || show.course != course->course)
    return 0;
  ++s_d.frames;
  const Space s = SpaceNow();
  const Box b = Place(s.picture);
  const float side = b.x1 - b.x0;
  if (!(side > 8))
    return 0;
  const int w = static_cast<int>(std::lround(side * s.fx)), h = static_cast<int>(std::lround(side * s.fy));
  RoadFor(course, w, h);
  menu_gx_2d();
  // Mirror mode (app_mirror.h): the course as the player sees it, left and right swapped: the road's picture read from its right
  // edge, each dot across the square's middle
  const bool mirrored = app_mirror_on() != 0;
  // The turn: your dot's way since the drawing before, as the map shows it, is up. Eased (0.2 s), held while the dot
  // stands, never taken from a jump across the map (a restore). The whole map is drawn about the square's middle,
  // TURNED of its size so that its corners stay near the square.
  constexpr float TURNED = 0.86f;
  {
    for (u32 i = 0; i < show.count && i < show.dots.size(); ++i)
    {
      const fzgx::MinimapDot& d = show.dots[i];
      if (d.role != fzgx::MinimapDot::You)
        continue;
      if (s_d.you_seen)
      {
        const float dx = (mirrored ? -1.0f : 1.0f) * (d.x - s_d.you_x), dy = d.y - s_d.you_y, len = std::sqrt(dx * dx + dy * dy);
        if (len > 0.0008f && len < 0.15f)
          s_d.turn_to = std::atan2(dx, dy);
      }
      s_d.you_seen = true, s_d.you_x = d.x, s_d.you_y = d.y;
      break;
    }
    float diff = s_d.turn_to - s_d.turn;
    while (diff > 3.14159265f)
      diff -= 6.2831853f;
    while (diff < -3.14159265f)
      diff += 6.2831853f;
    const double dt = std::min(0.1, std::max(0.0, s_d.now - s_d.turn_at));
    s_d.turn_at = s_d.now;
    s_d.turn += diff * (1.0f - std::exp(-static_cast<float>(dt) / 0.2f));
  }
  const float turn_c = std::cos(s_d.turn), turn_s = std::sin(s_d.turn);
  const float mid_x = (b.x0 + b.x1) / 2, mid_y = (b.y0 + b.y1) / 2;
  // a place given from the square's middle in the picture's pixels (y down), turned
  const auto turned = [&](float ox, float oy) -> P2 {
    return {mid_x + (ox * turn_c + oy * turn_s) * TURNED, mid_y + (-ox * turn_s + oy * turn_c) * TURNED};
  };
  if (s_d.road.id && s_d.road_course == course)  // (the road's opacity is in its pixels: the mark's is whole)
  {
    const float hs = side / 2;
    const u32 rgba = Rgba(0xFFFFFF, alpha);
    const float u0 = mirrored ? 1.0f : 0.0f, u1 = mirrored ? 0.0f : 1.0f;
    const P2 c0 = turned(-hs, -hs), c1 = turned(hs, -hs), c2 = turned(hs, hs), c3 = turned(-hs, hs);
    const menu_gx_vert quad[4] = {{c0.x * s.ex, c0.y * s.ey, -0.5f, rgba, u0, 0}, {c1.x * s.ex, c1.y * s.ey, -0.5f, rgba, u1, 0},
                                  {c2.x * s.ex, c2.y * s.ey, -0.5f, rgba, u1, 1}, {c3.x * s.ex, c3.y * s.ey, -0.5f, rgba, u0, 1}};
    menu_gx_draw(MENU_GX_QUADS, quad, 4, s_d.road.id);
  }
  // the dots, in the core's order (the last on top), placed at the road's fit
  const float edge = std::max(1.0f, EDGE * side);
  const float r_small = DOT * side + edge, r_big = BIG_DOT * side + edge;
  const float ring_in = BIG_DOT * side + 0.8f * edge, ring_out = BIG_DOT * side + 2.0f * edge;
  DotPicture(s_d.small, s_d.small_px, s, r_small, DOT * side / r_small, false);
  DotPicture(s_d.big, s_d.big_px, s, r_big, BIG_DOT * side / r_big, false);
  DotPicture(s_d.ring, s_d.ring_px, s, ring_out, ring_in / ring_out, true);
  const float half = side / 2 * s_d.road_scale;
  Quads small, big, ring;
  struct Marked
  {
    float x, y;
    u32 colour, symbol;
    bool you;
  };
  std::vector<Marked> marked;
  for (u32 i = 0; i < show.count && i < show.dots.size(); ++i)
  {
    const fzgx::MinimapDot& d = show.dots[i];
    const float x = d.x, y = d.y;
    const P2 at = turned((mirrored ? -x : x) * half, -y * half);
    const float px = at.x, py = at.y;
    const bool you = d.role == fzgx::MinimapDot::You;
    if (d.symbol != 0 && (d.symbol == fzgx::MinimapDot::SYMBOL_CROWN || (d.symbol >= 0x21 && d.symbol < 0x7F)))
    {
      marked.push_back({px, py, d.colour, d.symbol, you});  // (drawn after every plain dot)
      continue;
    }
    if (d.symbol != 0 && !s_d.told_char)
    {
      s_d.told_char = true;
      std::fprintf(stderr, "piconet-native: course map: the menu's face draws no U+%04X (map_char): the plain dot\n", d.symbol);
    }
    if (d.role == fzgx::MinimapDot::Racer)
      small.Add(s, s_d.small, px, py, Rgba(d.colour, alpha));
    else
      big.Add(s, s_d.big, px, py, Rgba(d.colour, alpha));
    if (you)
      ring.Add(s, s_d.ring, px, py, Rgba(0xFFFFFF, alpha));
  }
  small.Draw(s_d.small);
  big.Draw(s_d.big);
  ring.Draw(s_d.ring);
  if (!marked.empty())
  {
    // a mode's map_char in place of the dot, as big as the big dots and a little more, on top (minimap_draw.cpp)
    const float size = 2.6f * BIG_DOT * side;
    Quads rings;
    for (const Marked& m : marked)
    {
      if (m.symbol == fzgx::MinimapDot::SYMBOL_CROWN)
      {
        Crown(s, m.x, m.y, size + 2 * edge, Rgba(0x000000, RIM_OPACITY * alpha));
        Crown(s, m.x, m.y, size, Rgba(m.colour, alpha));
      }
      else
      {
        // the menu's display face (1080ths: the picture's height is 1080), its caps' middle on the dot
        const float k = 1080.0f / (s.picture.y1 - s.picture.y0);
        const char text[2] = {static_cast<char>(m.symbol), 0};
        m2_frame(app_picture_shape(), static_cast<uint32_t>(s.picture.x1));
        m2_group(0, 1, alpha);
        for (const P2 o : {P2{-1, 0}, P2{1, 0}, P2{0, -1}, P2{0, 1}})
          m2_tx((m.x + o.x * edge) * k, (m.y + o.y * edge) * k, MENU_DISPLAY_FACE, text, size * k, 2,
                Rgba(0x000000, RIM_OPACITY));
        m2_tx(m.x * k, m.y * k, MENU_DISPLAY_FACE, text, size * k, 2, Rgba(m.colour, 1));
        m2_group(0, 1, 1);
        menu_gx_2d();
      }
      if (m.you)
        rings.Add(s, s_d.ring, m.x, m.y, Rgba(0xFFFFFF, alpha));
    }
    rings.Draw(s_d.ring);
  }
  return 1;
}

// For the log at the program's end
void Summary()
{
  if (s_d.frames == 0)
    return;
  std::fprintf(stderr, "piconet-native: course map: drawn in %u pictures, %.3f ms each on average, at most %.3f\n", s_d.frames,
               s_d.draw_ms / s_d.frames, s_d.draw_most);
}
}  // namespace minimap_host

// The overlay's call (app_menu.c race_overlay, for menu.c's race overlay): `draw` 0 asks whether the map draws this
// frame, 1 draws it (between menu_gx_begin and menu_gx_end); 1 when it draws
extern "C" int app_core_minimap(int draw)
{
  APP_CORE_ENTRY;
  if (draw == 0)
    return minimap_host::Draw(1);
  const double t0 = minimap_host::Seconds();
  const int drawn = minimap_host::Draw(0);
  if (drawn)
  {
    const double ms = (minimap_host::Seconds() - t0) * 1e3;
    minimap_host::s_d.draw_ms += ms, minimap_host::s_d.draw_most = std::max(minimap_host::s_d.draw_most, ms);
  }
  return drawn;
}
