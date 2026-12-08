// (world-s2) THE HELD COURSE, the render worker's half (port/native/gfx/gfx_fzr_world.c the game thread's; its wire there in
// gfx_fzr_world.h, mirrored here: the bytes in the host's own order). The worker keeps each PIECE of world it was told (add, drop,
// what changed a frame) and, per HELD view, does what the course loop fn_1_9BBE4 did after its per-viewer evaluation: the
// content tests with that view's group mask, the matrix (bob, billboard, far clamp), the game's level-of-detail rules ported
// once (fn_1_79C88, fn_1_79E54, fn_1_7A240), the mine's model, the fade, the frustum (fn_1_54F5C) and the route: which meshes
// draw now and which are queued with their DrawOrdSys bucket (fn_1_5448C / fn_1_54448). Nothing here draws: models_draw.cpp
// turns the answer into rows. No device, no game: a unit test drives it (tests/fzr_world_unit).
#pragma once
#include <cstdint>
#include <vector>

namespace aurora::fzr::world {

enum : uint32_t { kHeld = 11, kPiece = 12, kDrop = 13, kFrame = 14 };
enum : uint32_t { kView = 1, kSort = 2, kEnd = 3, kMore = 4, kPose = 5, kPoseEnd = 6 };
// (world-s4) A MACHINE's POSE kept for other views (gfx_fzr_world.h WHeldPose): the rows until kPoseEnd are machine `seat`'s at level of
// detail `lod`, in the game's view's space; flags kPoseMain: drawn in the game's view too (else kept only)
enum : uint32_t { kPoseMain = 1 };
struct HeldPose { uint32_t sub, seat, lod, flags; };
// (world-s3) THE REGION's inputs of a view (gfx_fzr_world.h WRegion): kAll (the game's word with no followed machine: 0x80000000),
// else the place its trigger volumes are tested at, the groups it holds (the game's view: fn_1_9C724's group and stored totals as it
// used them) and a track node whose group it takes (-1 none). A view with no node and no groups of its own holds 0x7FFFFFFF: every
// group, covering (region_mask)
enum : uint32_t { kAll = 0, kAt = 1 };
struct Region {
  int32_t index;
  float pos[3];
  uint32_t mode, group;
};
enum : uint32_t { kMagic = 0x31435057u, kNone = 0xFFFFFFFFu, kSome = 0xFFFFFFFEu };

struct PieceHead {
  uint32_t magic, id, owner, look;
  uint32_t nPlace, nTable, nEntry, nModel, nMesh, nVol, nNode;
  float lod54, lod70, lod80, lodAC, lodB0, data4;
  float far, volScale, scrollF, v38Track;
  uint32_t fadeBase[2];
  uint32_t colDefault;
  uint32_t fx[4];
  uint32_t mineModel;
};
struct Place {
  uint32_t loop, rec, flags, groups, table, posed;
  float world[12], maxScale, fade, scroll[8];
  uint32_t smask;
};
struct Table { uint32_t flags, count, first; };
struct Entry { uint32_t id, model; float time; };
struct Model {
  uint32_t guest, attrs;
  float centre[3], radius;
  uint32_t countA, countB, firstMesh, nMesh;
  uint32_t w[3];
};
struct Mesh { uint32_t keyLo, keyHi; uint8_t hdr[16]; };
struct Vol { float m[12]; float half[3]; uint32_t flags; };
struct FrameHead { uint32_t id, nPlace, nMesh; };
struct HeldView {
  uint32_t sub, id, viewVer, nTpl;
  uint32_t mask, lap, rev, views, v0, bob;
  float clock;
  uint32_t underwater, off, lights[3], colour;
  uint32_t inBase, inCount, fullBase;
  float v38, clamp, K;
  float mtxB[12], planes[12], tan;
  uint32_t mark, rowFlags, venue, course;
  float machine[3];
  uint32_t hasMachine, nSlot, nS, nHook;
  Region region;  // (world-s3)
};
// (world-s3) another view of the held course (gfx_fzr_world.h WHeldMore): its camera the piece's last view's times `move`
enum : uint32_t { kMoreRect = 1 };
struct HeldMore {
  uint32_t sub, id, view, flags;
  float move[12];
  Region region;
  float rect[4], lod;
  uint32_t nMach, pad[2];  // (world-s4) then nMach x u32: the machines the view sees, seat | lod << 8
};
struct Tpl { uint32_t ver, hook, dst, z; };
struct Slot { uint32_t ix, slot; };
struct SRun { uint32_t ix, S; };
struct HookKey { uint32_t tpl, keyLo, keyHi, model0, flags; };
struct HeldSort { uint32_t sub, bucket, node; };
static_assert(sizeof(PieceHead) == 29 * 4 && sizeof(Place) == 29 * 4 && sizeof(HeldView) == 65 * 4 && sizeof(HeldMore) == 30 * 4 &&
                  sizeof(HeldPose) == 4 * 4,
              "the wire (gfx_fzr_world.h)");

// a piece as the worker keeps it (its own copy: the run's bytes live a frame)
struct Piece {
  PieceHead h{};
  uint32_t owner = 0;
  uint64_t seen = 0;  // (the frame a view last named it)
  uint32_t views = 0;  // (the views that named it: its first ones said in the log, models_draw.cpp)
  std::vector<Place> place;
  std::vector<Table> table;
  std::vector<Entry> entry;
  std::vector<Model> model;
  std::vector<Mesh> mesh;
  std::vector<Vol> vol;
  std::vector<uint32_t> nodeGroup;
};

// the store: add (a piece of the same owner replaced), drop, what changed; null: no such piece
bool add(const uint8_t* body, uint32_t n) noexcept;
void drop(uint32_t id) noexcept;
bool frame(const uint8_t* body, uint32_t n) noexcept;
Piece* piece(uint32_t id) noexcept;
uint32_t count() noexcept;
void clear() noexcept;

// a view's answer: what to draw of each placement that passed
struct Draw {
  uint32_t place, model, meshFirst, meshN;  // (meshes: the model's, from meshFirst, meshN of them)
  uint32_t tpl;                             // (the view's template: hook, destination alpha, depth write)
  uint32_t later;                           // (1: queued into the sorted pass at `bucket`)
  uint32_t one;                             // (1: the one-material path: every mesh with the model's first mesh's material)
  uint32_t bucket;                          // (the table's entry, from the full table's base)
  float m[12];                              // (the model-view matrix: mtxA)
  float alpha;                              // (the scene alpha: the level of detail's fade x the placement's)
};
struct ViewIn {
  const HeldView* v = nullptr;
  const Tpl* tpl = nullptr;
  uint32_t mask = 0;  // (the group mask to test with: the game's for its view)
};
struct Counts {
  uint32_t tested = 0, shown = 0, lod = 0, frustum = 0, drawn = 0, later = 0, noTpl = 0;
};
void evaluate(const Piece& p, const ViewIn& in, std::vector<Draw>& out, Counts& c) noexcept;

// (world-s3) THE REGION MASK of a view, worked out from the piece's data: fn_1_9C724's rule on the view's inputs: the trigger volumes
// holding the place (fn_1_1FC98), the water by the eye's height (Big Blue), the groups it holds, the track node's group;
// 0x80000000 when none
uint32_t region_mask(const Piece& p, const Region& in, const float eye[3], uint32_t venue, uint32_t course) noexcept;

// the bucket rule (fn_1_5448C): a model centre's entry of the table in force (count entries), from its base
uint32_t bucket_of(const float m[12], const float c[3], uint32_t count, float v38, float clamp, float K) noexcept;

}  // namespace aurora::fzr::world
