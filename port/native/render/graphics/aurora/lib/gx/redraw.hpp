#pragma once
// Pictures between two steps by drawing the true frame's translated draws again with corrected matrices (AURORA_REDRAW=1, off by
// default): no game code runs and nothing the game reads changes. See redraw.cpp.

#include "gx.hpp"

#include <array>
#include <memory>
#include <cstdint>
#include <string>
#include <vector>

namespace aurora::gx::redraw {
extern bool g_on;  // fixed at start(): the pictures between can be drawn (AURORA_REDRAW: with a window)
// (render1-vk77, E3) the frame being built draws pictures between: g_on and the setting asks them (gfx pictures_between_asked),
// decided ONCE a frame, at its first piece (aurora_present.cpp apply_settings; a frame begun by the pipelined decode never: it
// is a 60 frame), and read for that whole frame: its draws noted, its end held. Aurora's thread's (the frame's decode)
extern bool g_live;
void start() noexcept;

constexpr uint32_t MostMachines = 30;
constexpr uint32_t HostKinds = 8;  // aurora_present.h AURORA_REDRAW_HOST_KINDS
constexpr uint32_t ObjectSlots = 255;  // aurora_present.h AURORA_REDRAW_OBJECT_SLOTS
constexpr uint32_t FlatSlots = 64;  // aurora_present.h AURORA_REDRAW_FLAT_SLOTS
constexpr uint32_t MostScreens = 4;  // aurora_present.h AURORA_REDRAW_SCREENS (Versus's split screen)
using Matrix = std::array<float, 16>;  // row-major, column vectors, last row 0 0 0 1
struct Picture {
  float fraction = 0;  // of a field after the true picture
  Matrix camera{};     // the world's correction: the picture's view times the true view's inverse
  std::array<Matrix, MostMachines> machine{};  // machine i's: its pose at the picture too
  // the host's own drawing in its camera's frame (AURORA_TAG_VIEW with sub-kind 1 + j, aurora_present_redraw_host): each the identity
  // unless told
  static constexpr Matrix One{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  std::array<Matrix, HostKinds> host{One, One, One, One, One, One, One, One};
  // the object slots' whole corrections (AURORA_TAG_OBJECT, aurora_present_redraw_objects): the first Request::objects are told
  std::array<Matrix, ObjectSlots> object{};
  // the flat slots' whole corrections (AURORA_TAG_FLAT, aurora_present_redraw_flat): the first Request::flats are told
  std::array<Matrix, FlatSlots> flat{};
  // layer 1's own (Request::layer, aurora_present_redraw_layer): its camera's correction and each of its machines'
  Matrix layerCamera{One};
  std::array<Matrix, MostMachines> layerMachine{};
  // screens 1 to Request::screens - 1 (aurora_present_redraw_views): each screen's camera correction and its machines', as camera
  // and machine are screen 0's
  std::array<Matrix, MostScreens - 1> screenCamera{};
  std::array<std::array<Matrix, MostMachines>, MostScreens - 1> screenMachine{};
};
// A further screen's own request (Versus's split screen, aurora_present_redraw_views): its view and its machines' places in it
struct ScreenRequest {
  std::uint32_t machines = 0;
  std::array<std::array<float, 3>, MostMachines> at{};
  std::array<float, 12> view{};
};
// Layer 1's own request (aurora_present_redraw_layer): another race drawn into the frame, its draws classed by its own view and machines
struct LayerRequest {
  bool on = false;
  std::uint32_t machines = 0;
  std::array<std::array<float, 3>, MostMachines> at{};  // its machines' places in its true view
  std::array<float, 12> view{};
};
struct Request {
  std::uint32_t machines = 0;  // a bit for each machine with a place
  std::array<std::array<float, 3>, MostMachines> at{};  // machine i's place in the true picture's view
  std::vector<Picture> pictures;
  std::uint32_t objects = 0;  // the object slots told for every picture (0: none, such draws by their data's class)
  std::uint32_t flats = 0;    // the flat slots told for every picture (0: none, such draws as drawn)
  // The true picture's view (the game's 3x4, row-major), when the host tells it: the game's draws carry it in their matrices, so only
  // with it can a draw's own place in the world be read (what stands still there is the world's, whichever machine is near)
  bool hasView = false;
  std::array<float, 12> view{};
  LayerRequest layer;
  // Versus's split screen: the screens told (1: the one screen's, the fields above), screens 1 to screens - 1 in `screen`
  std::uint32_t screens = 1;
  std::array<ScreenRequest, MostScreens - 1> screen{};
};


// Versus's split screen: the screen a viewport (the game's logical one: left, top, width, height, near, far) is in the frame, as the
// core numbers its cameras: 0 the top left (and the whole picture), then by top and left: two screens top / bottom 0 1; three or
// four in quarters 0 1 / 2 3. A request of fewer screens takes screen 0's for the rest
u32 screen_of(const float viewport[6]) noexcept;
// The frame's notes, taken on Aurora's thread as it ends (they go with the frame through the render worker)
struct Note {
  u32 uniformOffset = 0, projAt = 0, pass = 0, texture = 0;
  u32 firstPosition = 0, positions = 0;  // in the frame's position list (three floats each)
  std::array<float, 12> mtx{};
  std::array<float, 16> proj{};  // the GX projection, row-major (clip = proj * view position)
  bool perspective = false, vertexMatrices = false;
  u32 tag = 0;  // the game's draw mark of its first draw (g_drawTag; rt_format.hpp tag_machine, tag_kind)
  bool host = false;  // GX_AURORA_HOST_SCOPE: the host's own drawing
  // GX_AURORA_LAYER: the layer it was drawn in (0 the shown race), that layer's host correction kind and followed machine
  u8 layer = 0;
  s8 layerHost = -1, layerFollowed = -1;
  u8 layerScale = 1;  // its layer's picture divisor (GX_AURORA_LAYER: 2 drawn at half the picture's size)
  u8 screen = 0;  // Versus's split screen: the frame's viewport it was drawn in, by top then left (0 the first, the one screen's)
  u32 prevAt = 0;  // AURORA_GBUF: its uniform's projection of the picture before (gbuffer.hpp Block, 64 bytes), 0 none
  u64 key = 0;     // AURORA_GBUF: what the same draw is known by in the next frame (its mark, texture, count, first bytes, arrays)
  s8 recKind = -1;  // (nogx6j, the tests' AURORA_TEST_NOTE_PAINT / AURORA_TEST_CAMERA_LOG: the record kind note_values read, -1 none)
};
// A run of a view-space draw's vertices in the frame's vertex buffer: what a picture between moves vertex by vertex
struct Segment {
  u32 note = 0, vertexAt = 0, count = 0, stride = 0, positionAt = 0;
  bool lines = false;  // a line draw (an arc): moved whole with the machine its nearest vertex is near
  u32 alignedAt = 0, alignedBytes = 0, bytesAt = 0;  // its bytes, widened to whole words, at bytesAt in Notes::bytes
};
struct Notes {
  std::vector<Note> notes;
  std::vector<float> positions;
  std::vector<Segment> segments;
  std::vector<u8> bytes;
  u64 split = 0;  // draws sharing a uniform with a draw of another matrix: they take the first's correction
  u64 copy = 0;   // the frame's copy (note_feed), 0 not told: the check's (a frame not drawn between two held ones is a gap)
};
Notes take_notes() noexcept;
// Aurora's thread, before a frame's bytes are decoded: its copy (the notes taken at its end carry it)
void note_feed(u64 copy) noexcept;
u64 feed_copy() noexcept;  // (render1-vk165) the copy of the frame being decoded now (the stream thread: THE LOAD's COVER CHECK's mark)
// AURORA_GBUF: the render worker, at a true frame's end, before its notes are held (the frame held is still the one before) and
// before its uniforms go to the GPU: each draw's projection of the picture shown before written into `uniforms` (the frame's
// mapped uniforms): the same draw of the held frame found by its key, its own matrix then, and the correction of its class to
// the last picture between shown (none: the held frame's own). From the draws and the redraw's own requests alone.
void motion_true_frame(const Notes& fresh, u8* uniforms, std::size_t bytes, u8* also = nullptr) noexcept;  // (also: the host copy, the same places)
// The render worker, at the true frame's end and before its vertex bytes go: the segments' bytes kept
void keep_vertices(Notes& notes, const u8* vertices, std::size_t size) noexcept;

// The render worker, at the true frame's end: the notes of the frame it now holds
void hold(Notes&& notes) noexcept;

// The render worker: one picture of the held frame. False when nothing is held.
bool draw_picture(const Request& request, std::size_t index);
// (render1-vk118) THE MARK CHECK over the rows: the render worker, each layer 0 race row as its slot is put: its mark and the class
// the slot took (`machine0`: machine 0's class in the row's block); read in the check's line
// the render1-vk141 `why`: bit 0 a model's row (else an immediate one), bits 1-8 the slot's flags (fzr batch.hpp kSlot*); the first 32
// rows against their mark of a run are each named by a line ("[redraw] a row against its mark")
void mark_check_row(uint32_t mark, uint32_t cls, uint32_t machine0, uint32_t why) noexcept;
// A test: the next classification of a held frame writes its draws' table to this file
void table_next(std::string path) noexcept;
// A test: the draws of this first texture drawn uncorrected in the pictures after (0: none; 1: no vertex moved)
void test_uncorrected(u32 texture) noexcept;

struct Counts {
  u64 pictures = 0, world = 0, machine = 0, whole = 0, icon = 0, flat = 0, offscreen = 0, splits = 0, frames = 0, uniformBytes = 0;
  u64 byVertex = 0, unreadable = 0, moved = 0, over = 0, written = 0;
  u64 stood = 0;  // draws near a machine left with the world: they stand still in it (the course's own, drawn from the world's origin)
  // the game's marks against the classes: draws marked a machine's body, of which the class moved with that machine, with another, or with none
  u64 tagged = 0, tagSame = 0, tagOther = 0, tagNone = 0;
  u64 host = 0, hostUnmarked = 0;  // GX_AURORA_HOST_SCOPE: the host's draws, and of them those not marked AURORA_TAG_VIEW
  u64 objects = 0;  // AURORA_TAG_OBJECT's draws classed by their slot (aurora_present_redraw_objects)
  // AURORA_TAG_FLAT's draws classed by their slot (aurora_present_redraw_flat)
  u64 flats = 0;
};
Counts counts() noexcept;
} // namespace aurora::gx::redraw
