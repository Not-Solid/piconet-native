// fzr_world_unit (world-s2): THE HELD COURSE's store and per-view port (lib/fzr/world.cpp) on a made-up piece: no game, no device.
// A piece added, replaced by its owner's next, dropped; a frame's changes applied; per view the content tests (the group mask, the
// lap bits, hidden), the frustum, the level of detail by distance, the queued translucent meshes and their bucket; the region mask
// worked out from the data (world-s3: fn_1_9C724's rule on a view's inputs: the track node, a trigger volume, the water switch, the
// groups given (the game's group and stored), every group covering). Exit 0: every check held.
//   g++ -std=c++17 -O1 -I lib lib/fzr/world.cpp tests/fzr_world_unit/fzr_world_unit.cpp -o fzr_world_unit && ./fzr_world_unit
#include "fzr/world.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace aurora::fzr::world;
namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_fail += ok ? 0 : 1;
}
template <class T>
void put(std::vector<uint8_t>& b, const T& v) {
  const size_t n = b.size();
  b.resize(n + sizeof v);
  std::memcpy(b.data() + n, &v, sizeof v);
}
Place place(uint32_t loop, float x, float y, float z, uint32_t groups, uint32_t flags) {
  Place p{};
  p.loop = loop, p.rec = 0x80400000u + 0x40u * loop, p.flags = flags, p.groups = groups, p.table = 4, p.posed = 1;
  const float w[12] = {1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z};
  std::memcpy(p.world, w, sizeof w);
  p.maxScale = 1.f;
  return p;
}
// two models (near 0: opaque 1 + translucent 1; far 1: opaque 1), a scene object choosing by distance (thresholds 0 and 100:
// fn_1_79C88's flag 2 rule: the view-space depth against each entry's time)
std::vector<uint8_t> piece_of(uint32_t id, uint32_t owner, const std::vector<Place>& places) {
  std::vector<uint8_t> b;
  PieceHead h{};
  h.magic = kMagic, h.id = id, h.owner = owner;
  h.nPlace = static_cast<uint32_t>(places.size()), h.nTable = 5, h.nEntry = 2, h.nModel = 2, h.nMesh = 3, h.nVol = 1, h.nNode = 2;
  h.lod54 = 1.f, h.lod70 = 0.f, h.lod80 = 1.f, h.lodAC = 0.f, h.lodB0 = 1.f, h.data4 = 0.f;
  h.far = 10000.f, h.volScale = 1.f, h.scrollF = 1.f, h.v38Track = 0.f;
  const double one = 1.0;
  std::memcpy(h.fadeBase, &one, 8);
  h.colDefault = 0xFFFFFFFFu, h.fx[0] = 0, h.fx[1] = 1, h.fx[2] = 2, h.fx[3] = 3, h.mineModel = kNone;
  put(b, h);
  for (const Place& p : places)
    put(b, p);
  for (int i = 0; i < 4; ++i)
    put(b, Table{0, 0, 0});
  put(b, Table{2, 2, 0});
  put(b, Entry{0x10, 0, 100.f});
  put(b, Entry{0x00, 1, 1e9f});
  Model m0{};
  m0.guest = 0x80500000u, m0.centre[0] = m0.centre[1] = m0.centre[2] = 0.f, m0.radius = 5.f, m0.countA = 1, m0.countB = 1, m0.firstMesh = 0, m0.nMesh = 2;
  Model m1 = m0;
  m1.guest = 0x80510000u, m1.countB = 0, m1.firstMesh = 2, m1.nMesh = 1;
  put(b, m0), put(b, m1);
  for (uint32_t k = 0; k < 3; ++k)
    put(b, Mesh{0x80500100u + k, 0, {}});
  put(b, Vol{{1, 0, 0, 50, 0, 1, 0, 0, 0, 0, 1, 0}, {10, 10, 10}, 0x100u});  // (its frame as the game makes it: at x 50, not turned)
  put(b, uint32_t{0x1});
  put(b, uint32_t{0x2});
  return b;
}
HeldView view_of() {
  HeldView v{};
  v.sub = kView, v.id = 1, v.viewVer = 1, v.nTpl = 3;
  v.mask = 0x1, v.lap = 0x20, v.views = 1;
  const float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // (the eye at the origin, looking down -z)
  std::memcpy(v.mtxB, m, sizeof m);
  const float s = 0.70710678f;  // (four planes 45 degrees out: left, right, top, bottom, normals into the frustum)
  const float planes[12] = {s, 0, -s, -s, 0, -s, 0, s, -s, 0, -s, -s};
  std::memcpy(v.planes, planes, sizeof planes);
  v.tan = 1.f, v.inBase = 0x80600000u, v.inCount = 64, v.fullBase = 0x80600000u, v.clamp = 1.f, v.K = 100.f;
  return v;
}
const Tpl kTpl[3] = {{1, 0, 255, 0}, {2, 0, 255, 1}, {3, 0, 128, 0}};
}  // namespace

int main() {
  clear();
  const std::vector<Place> places = {
      place(0, 0, 0, -50, 0x1, 0x800000u),               // in front, near: model 0 (its translucent mesh queued)
      place(1, 0, 0, 50, 0x1, 0x800000u),                // behind the eye: the frustum
      place(2, 0, 0, -50, 0x2, 0x800000u),               // another group: the mask
      place(3, 0, 0, -50, 0x1, 0x800000u | 0x80000000u),  // hidden
      place(4, 0, 0, -500, 0x1, 0x800000u),              // far: model 1
      place(5, 0, 0, -50, 0x1, 0x800000u | 0x40u),       // a lap bit not this lap's
      place(6, 0, 0, -50, 0x1, 0x000000u),               // not shown
  };
  auto b = piece_of(1, 7, places);
  check(add(b.data(), static_cast<uint32_t>(b.size())), "a piece added");
  check(count() == 1 && piece(1) != nullptr && piece(1)->place.size() == places.size(), "it is held, whole");
  b[0] ^= 1;
  check(!add(b.data(), static_cast<uint32_t>(b.size())) && count() == 1, "a bad piece refused, the held one kept");
  b[0] ^= 1;
  check(!add(b.data(), static_cast<uint32_t>(b.size()) - 4) && count() == 1, "a cut piece refused");

  HeldView v = view_of();
  std::vector<Draw> out;
  Counts c;
  evaluate(*piece(1), ViewIn{&v, kTpl, v.mask}, out, c);
  uint32_t seen = 0;
  for (const Draw& d : out)
    seen |= 1u << d.place;
  check(seen == ((1u << 0) | (1u << 4)), "the content tests, the frustum: placements 0 and 4 drawn");
  check(c.tested == 7 && c.shown == 3 && c.frustum == 2, "the counts: 7 tested, 3 shown, 2 in the frustum");
  const Draw* near0 = nullptr;
  const Draw* later0 = nullptr;
  for (const Draw& d : out)
    if (d.place == 0)
      (d.later ? later0 : near0) = &d;
  check(near0 != nullptr && near0->model == 0 && near0->meshN == 1 && near0->tpl == 0, "near: model 0's opaque mesh now (depth write on)");
  check(later0 != nullptr && later0->meshFirst == 1 && later0->meshN == 1 && later0->bucket < 64, "its translucent mesh queued, in the table");
  for (const Draw& d : out)
    if (d.place == 4)
      check(d.model == 1 && !d.later, "far: model 1, every mesh now (no translucent)");
  {  // the bucket: farther, higher
    const float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    const float a[3] = {0, 0, -10}, z[3] = {0, 0, -1000};
    check(bucket_of(m, a, 64, 0, 1, 100) < bucket_of(m, z, 64, 0, 1, 100), "the bucket grows with the distance");
  }
  // (world-s3) the region mask from a view's inputs: a track node's group, a volume, the water, the groups held, all, every group
  {
    const float a[3] = {0, 0, -20}, bpos[3] = {0, 0, -180}, vol[3] = {52, 0, 0}, eyeHi[3] = {0, 200, 0}, eyeLo[3] = {0, 50, 0};
    auto in = [](int32_t node, const float p[3], uint32_t mode, uint32_t group = 0) {
      Region r{};
      r.index = node, r.pos[0] = p[0], r.pos[1] = p[1], r.pos[2] = p[2], r.mode = mode, r.group = group;
      return r;
    };
    Piece& pc = *piece(1);
    check(region_mask(pc, in(0, a, kAt), a, 0, 1) == 0x1, "the region: node 0's group");
    check(region_mask(pc, in(1, bpos, kAt), bpos, 0, 1) == 0x2, "the region: node 1's group");
    check(region_mask(pc, in(-1, a, kAt, 0x2), a, 0, 1) == 0x2, "held: the groups given (the game's), no node");
    check(region_mask(pc, in(0, a, kAt, 0x40), a, 0, 1) == 0x41, "a node's group and the groups held together");
    check(region_mask(pc, in(0, vol, kAt), vol, 0, 1) == (0x1u | 0x100u), "the region: a trigger volume's bits added");
    check((region_mask(pc, in(0, a, kAt), eyeHi, 4, 14) & 0x30u) == 0x20u, "the water: above (Big Blue's rule)");
    check((region_mask(pc, in(0, a, kAt), eyeLo, 4, 14) & 0x30u) == 0x10u, "the water: under");
    check(region_mask(pc, in(0, a, kAll), a, 0, 1) == 0x80000000u, "all: 0x80000000 alone");
    const float nowhere[3] = {5000, 5000, 5000};
    check(region_mask(pc, in(-1, nowhere, kAt), nowhere, 0, 1) == 0x80000000u, "nothing found: 0x80000000 (the game's rule)");
    check(region_mask(pc, in(-1, a, kAt, 0x7FFFFFFFu), a, 0, 1) == 0x7FFFFFFFu, "no node: every group held covers");
    check(region_mask(pc, in(-1, a, kAt, 0x7FFFFFFFu), eyeLo, 4, 14) == 0x7FFFFFFFu, "every group covers the water's both sides");
  }
  // the per-view mask: a view whose mask is node 1's group sees placement 2 only
  {
    out.clear();
    Counts c2;
    evaluate(*piece(1), ViewIn{&v, kTpl, 0x2}, out, c2);
    check(out.size() == 2 && out[0].place == 2, "per view: another view's mask, its own placements");
  }
  // a frame's change: placement 0 moved behind the eye; placement 4 hidden
  {
    std::vector<uint8_t> f;
    put(f, FrameHead{1, 2, 1});
    Place p0 = places[0];
    p0.world[11] = 50.f;
    put(f, uint32_t{0}), put(f, p0);
    Place p4 = places[4];
    p4.flags |= 0x80000000u;
    put(f, uint32_t{4}), put(f, p4);
    put(f, uint32_t{1});
    const uint8_t hdr[16] = {1, 2, 3, 4};
    f.insert(f.end(), hdr, hdr + 16);
    check(frame(f.data(), static_cast<uint32_t>(f.size())), "a frame applied");
    out.clear();
    Counts c3;
    evaluate(*piece(1), ViewIn{&v, kTpl, v.mask}, out, c3);
    check(out.empty(), "after the frame: placement 0 behind, 4 hidden: nothing drawn");
    check(piece(1)->mesh[1].hdr[0] == 1 && piece(1)->mesh[1].hdr[3] == 4, "a mesh header's colours changed");
  }
  // add and drop mid-race: the same owner's next piece replaces; another owner's stands beside; a drop lets go
  {
    auto b2 = piece_of(2, 7, places);
    check(add(b2.data(), static_cast<uint32_t>(b2.size())) && count() == 1 && piece(1) == nullptr && piece(2) != nullptr,
          "the same owner's next piece replaces the one before");
    auto b3 = piece_of(3, 8, places);
    check(add(b3.data(), static_cast<uint32_t>(b3.size())) && count() == 2, "another owner's piece held beside it");
    drop(2);
    check(count() == 1 && piece(2) == nullptr && piece(3) != nullptr, "a drop lets go of that piece only");
    v.id = 3;
    out.clear();
    Counts c4;
    evaluate(*piece(3), ViewIn{&v, kTpl, v.mask}, out, c4);
    check(c4.frustum == 2, "the piece added after a drop draws");
    auto b3again = piece_of(3, 8, places);
    check(add(b3again.data(), static_cast<uint32_t>(b3again.size())) && count() == 1 && piece(3) != nullptr, "a piece told again replaces itself");
    drop(3);
    check(count() == 0, "its race freed: its DROP lets it go");
  }
  std::printf("%s: %d failed\n", g_fail ? "FAIL" : "PASS", g_fail);
  return g_fail ? 1 : 0;
}
