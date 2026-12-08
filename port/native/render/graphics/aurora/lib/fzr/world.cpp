// (world-s2) THE HELD COURSE, the render worker's half: the store and the per-view port of the course loop (world.hpp).
#include "world.hpp"

#include <cmath>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>
#include <unordered_map>

namespace aurora::fzr::world {
namespace {
std::unordered_map<uint32_t, std::unique_ptr<Piece>> g_pieces;

template <class T>
bool take(const uint8_t*& p, const uint8_t* end, std::vector<T>& v, uint32_t n) noexcept {
  if (static_cast<size_t>(end - p) < size_t{n} * sizeof(T))
    return false;
  v.resize(n);
  if (n != 0)
    std::memcpy(v.data(), p, size_t{n} * sizeof(T));
  p += size_t{n} * sizeof(T);
  return true;
}

// ---- 3x4 matrices (rows), as the engine math library keeps mtxA ----
void mul(const float a[12], const float b[12], float o[12]) noexcept {
  float t[12];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c)
      t[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.f);
  std::memcpy(o, t, sizeof t);
}
void point(const float m[12], const float p[3], float o[3]) noexcept {
  for (int r = 0; r < 3; ++r)
    o[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
}
constexpr double kPi = 3.14159265358979323846;
float sin_s16(int32_t a) noexcept { return static_cast<float>(std::sin(static_cast<int16_t>(a) * (kPi / 32768.0))); }
float cos_s16(int32_t a) noexcept { return static_cast<float>(std::cos(static_cast<int16_t>(a) * (kPi / 32768.0))); }
int32_t atan2_s16(float y, float x) noexcept { return static_cast<int16_t>(std::lround(std::atan2(y, x) * (32768.0 / kPi))); }
void rotate_x(float m[12], int32_t a) noexcept {  // (mathutil_mtxA_rotate_x: mtxA = mtxA Rx)
  const float s = sin_s16(a), c = cos_s16(a);
  for (int r = 0; r < 3; ++r) {
    const float y = m[4 * r + 1], z = m[4 * r + 2];
    m[4 * r + 1] = y * c + z * s, m[4 * r + 2] = z * c - y * s;
  }
}
void rotate_y(float m[12], int32_t a) noexcept {
  const float s = sin_s16(a), c = cos_s16(a);
  for (int r = 0; r < 3; ++r) {
    const float x = m[4 * r], z = m[4 * r + 2];
    m[4 * r] = x * c - z * s, m[4 * r + 2] = x * s + z * c;
  }
}
// fn_8006E294: the negated inverse-rotated translation of mtxA (the eye in the object's own frame)
void eye_of(const float m[12], float o[3]) noexcept {
  for (int c = 0; c < 3; ++c)
    o[c] = -(m[c] * m[3] + m[4 + c] * m[7] + m[8 + c] * m[11]);
}

// ---- the level-of-detail rules (screen_effect.c fn_1_79C88, fn_1_79E54, fn_1_7A240, fn_1_7A67C), the model as an index ----
struct Lod {
  const Piece& p;
  const float* m;  // (mtxA)
  float tan;
  float depth_of(uint32_t model) const noexcept {
    float o[3];
    point(m, p.model[model].centre, o);
    return -o[2];
  }
};
const Entry* entries(const Piece& p, const Table& t) noexcept { return t.count != 0 && t.first + t.count <= p.entry.size() ? &p.entry[t.first] : nullptr; }
uint32_t lod_79C88(const Lod& L, const Table& t, uint32_t& type, uint32_t reverse, float value) noexcept {
  const PieceHead& c = L.p.h;
  const Entry* e = entries(L.p, t);
  if (e == nullptr || e[0].model >= kSome)
    return kNone;
  const Model& data = L.p.model[e[0].model];
  const float phase = L.depth_of(e[0].model), limit = -L.m[11];
  int32_t index = 0;
  const int32_t count = static_cast<int32_t>(t.count);
  if ((t.flags & 2) != 0) {
    if (!(limit < c.lodAC))
      while (index < count && !(limit < e[index].time))
        ++index;
  } else if (!(phase < c.lodAC)) {
    const float tmp = c.lodB0 * data.radius;
    value = tmp * value;
    const float factor = phase * L.tan, inv = c.lod80;
    while (index < count && !(value > (e[index].time / inv) * factor))
      ++index;
  }
  if (index < count && e[index].model != kNone) {
    int32_t at = index;
    if (reverse != 0) {
      for (int32_t i = index; i < count; ++i, ++at)
        if (e[at].model == kNone)
          break;
      --at;
    }
    type = e[at].id;
    return e[at].model;
  }
  type = 0;
  return kNone;
}
float clampf(float lo, float hi, float v) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
// fn_1_79E54 (arg3 null) and fn_1_7A240 (fx: arg3) share their walk; `seven` picks 7A240's reads
uint32_t lod_walk(const Lod& L, const Table& own, const Table* fx, uint32_t& outId, float& outF, uint32_t advance, float scale, bool seven) noexcept {
  const PieceHead& c = L.p.h;
  outF = c.lod54;
  const Entry* e0 = entries(L.p, own);
  if (e0 == nullptr || e0[0].model >= kSome)
    return kNone;
  const uint32_t objModel = e0[0].model;
  const Model& obj = L.p.model[objModel];
  const Table& tbl = (seven && fx != nullptr) ? *fx : own;
  const Entry* te = entries(L.p, tbl);
  if (te == nullptr)
    return kNone;
  const int32_t count = static_cast<int32_t>(tbl.count);
  const bool has40 = (tbl.flags & 0x40) != 0, has1 = (tbl.flags & 1) != 0;
  const int32_t n30 = has40 ? count - 2 : count, n31 = has1 ? n30 - 1 : n30;
  float result = (tbl.flags & 0x80) != 0 ? c.lod70 : c.data4;
  const float depth = L.depth_of(objModel);
  float dist = seven ? ((own.flags & 2) != 0 ? -L.m[11] : depth) : -L.m[11];
  if (seven && fx != nullptr)
    dist -= obj.radius;
  int32_t i = 0;
  const Entry* e = te;
  auto at = [&](int32_t k) -> const Entry& { return te[k < 0 ? 0 : (k >= count ? count - 1 : k)]; };
  if ((tbl.flags & 2) != 0) {
    if (!(dist < c.lodAC))
      for (i = 0; i < count; ++i, ++e)
        if (dist < e->time) {
          if (has1) {
            result = dist;
            const Entry& p = at(n30 - 1);
            const float prev = at(n30 - 2).time;
            outF = clampf(c.lod70, c.lod54, (dist - prev) / (p.time - prev));
          }
          if (has40) {
            if ((tbl.flags & 0x80) == 0)
              scale = c.lodB0 * obj.radius * scale, result = c.lod80 * scale / (depth * L.tan);
            else if (!has1)
              result = dist;
          }
          break;
        }
  } else if (!(depth < c.lodAC)) {
    const float scaled = c.lodB0 * obj.radius * scale, k = depth * L.tan;
    for (i = 0; i < n31; ++i, ++e) {
      const float t = e->time / c.lod80;
      if (scaled > t * k) {
        if (has1) {
          result = c.lod80 * scaled / k;
          const Entry& p = at(n30 - 1);
          const float prev = at(n30 - 2).time;
          outF = clampf(c.lod70, c.lod54, (result - prev) / (p.time - prev));
        }
        if (has40) {
          if ((tbl.flags & 0x80) != 0)
            result = dist;
          else if (!has1)
            result = c.lod80 * scaled / k;
        }
        break;
      }
    }
  }
  if (i < n31 && i < count && e->model != kNone) {
    uint32_t got = e->model;
    if (!seven && advance != 0 && i != n31 - 1)
      for (int32_t j = i; j < n31 - 1; ++j) {
        ++e;
        if (e->model == kNone) {
          --e;
          break;
        }
      }
    if (!seven)
      got = e->model;
    else if (fx != nullptr) {  // (fn_1_7A67C(arg0): the own table's last entry, less one for flag 1, less two for 0x40)
      int32_t index = static_cast<int32_t>(own.count) - 1;
      if ((own.flags & 1) != 0)
        --index;
      if ((own.flags & 0x40) != 0)
        index -= 2;
      got = index >= 0 && index < static_cast<int32_t>(own.count) ? e0[index].model : kNone;
    } else
      got = objModel;
    if (has40 && outF >= c.lod54) {
      const Entry& p = at(count - 1);
      const float end = p.time;
      outF = clampf(c.lod70, c.lod54, (end - result) / (end - at(count - 2).time));
    }
    if (outF > c.lod70 && got < kSome) {
      outId = e->id;
      return got;
    }
  }
  outId = 0;
  return kNone;
}
}  // namespace

bool add(const uint8_t* body, uint32_t n) noexcept {
  const uint8_t* p = body;
  const uint8_t* end = body + n;
  if (n < sizeof(PieceHead))
    return false;
  auto pc = std::make_unique<Piece>();
  std::memcpy(&pc->h, p, sizeof(PieceHead));
  p += sizeof(PieceHead);
  const PieceHead& h = pc->h;
  if (h.magic != kMagic)
    return false;
  if (!take(p, end, pc->place, h.nPlace) || !take(p, end, pc->table, h.nTable) || !take(p, end, pc->entry, h.nEntry) ||
      !take(p, end, pc->model, h.nModel) || !take(p, end, pc->mesh, h.nMesh) ||
      !take(p, end, pc->vol, h.nVol) || !take(p, end, pc->nodeGroup, h.nNode))
    return false;
  for (const Entry& e : pc->entry)
    if (e.model < kSome && e.model >= h.nModel)
      return false;
  for (const Model& m : pc->model)
    if (m.firstMesh + m.nMesh > h.nMesh)
      return false;
  for (const Place& q : pc->place)
    if (q.table >= h.nTable)
      return false;
  for (const uint32_t f : h.fx)
    if (f >= h.nTable)
      return false;
  pc->owner = h.owner;
  if (const Piece* was = piece(h.id); was != nullptr)  // (the same piece told again: its views go on)
    pc->views = was->views, pc->seen = was->seen;
  for (auto it = g_pieces.begin(); it != g_pieces.end();)  // (a piece of the same owner: the one before it let go)
    it = it->second->owner == h.owner ? g_pieces.erase(it) : std::next(it);
  g_pieces[h.id] = std::move(pc);
  return true;
}
void drop(uint32_t id) noexcept { g_pieces.erase(id); }
bool frame(const uint8_t* body, uint32_t n) noexcept {
  if (n < sizeof(FrameHead))
    return false;
  FrameHead fh;
  std::memcpy(&fh, body, sizeof fh);
  Piece* pc = piece(fh.id);
  if (pc == nullptr)
    return false;
  const uint8_t* p = body + sizeof fh;
  const uint8_t* end = body + n;
  for (uint32_t k = 0; k < fh.nPlace; ++k) {
    if (end - p < static_cast<ptrdiff_t>(4 + sizeof(Place)))
      return false;
    uint32_t ix;
    std::memcpy(&ix, p, 4);
    if (ix < pc->place.size()) {
      Place q;
      std::memcpy(&q, p + 4, sizeof q);
      if (q.table < pc->table.size())
        pc->place[ix] = q;
    }
    p += 4 + sizeof(Place);
  }
  for (uint32_t k = 0; k < fh.nMesh; ++k) {
    if (end - p < 20)
      return false;
    uint32_t ix;
    std::memcpy(&ix, p, 4);
    if (ix < pc->mesh.size())
      std::memcpy(pc->mesh[ix].hdr, p + 4, 16);
    p += 20;
  }
  return true;
}
Piece* piece(uint32_t id) noexcept {
  const auto it = g_pieces.find(id);
  return it != g_pieces.end() ? it->second.get() : nullptr;
}
uint32_t count() noexcept { return static_cast<uint32_t>(g_pieces.size()); }
void clear() noexcept { g_pieces.clear(); }

uint32_t bucket_of(const float m[12], const float c[3], uint32_t count, float v38, float clamp, float K) noexcept {
  float v[3];
  point(m, c, v);
  float z = -v[2];
  if (z < clamp)
    z = clamp;
  float sum = v[0] * v[0];
  sum += v[1] * v[1];
  sum += z * z;
  float d = std::sqrt(sum);
  d = v38 + d - clamp;
  if (d < 0.f || count == 0)
    return 0;
  int32_t index = static_cast<int32_t>(static_cast<float>(count) * d / (d + K));
  if (index >= static_cast<int32_t>(count))
    index = static_cast<int32_t>(count) - 1;
  return index < 0 ? 0u : static_cast<uint32_t>(index);
}

void evaluate(const Piece& p, const ViewIn& in, std::vector<Draw>& out, Counts& cnt) noexcept {
  const HeldView& v = *in.v;
  const PieceHead& h = p.h;
  double fadeBase;
  std::memcpy(&fadeBase, h.fadeBase, 8);
  const uint32_t first = v.inBase >= v.fullBase ? (v.inBase - v.fullBase) / 8u : 0u;
  auto tpl_of = [&](uint32_t hook, uint32_t dst, uint32_t z) -> uint32_t {
    for (uint32_t k = 0; k < v.nTpl; ++k)
      if (in.tpl[k].hook == hook && in.tpl[k].dst == dst && in.tpl[k].z == z)
        return k;
    return kNone;
  };
  float v38 = v.v38;  // (DrawOrdSys's value_38 as the loop has it: the start's, then what its routes set on the way)
  for (uint32_t k = 0; k < p.place.size(); ++k) {
    const Place& q = p.place[k];
    const uint32_t f = q.flags;
    ++cnt.tested;
    if (q.posed == 0 || (f & 0x800000u) == 0 || (q.groups & in.mask) == 0 || ((f & 0xE0u) != 0 && (f & v.lap) == 0) || (f & 0x80000000u) != 0)
      continue;
    ++cnt.shown;
    float m[12];
    std::memcpy(m, v.mtxB, sizeof m);
    if ((f & 0x100000u) != 0) {  // (the bob: lbl_8006D1BC's sine and cosine, mtxA translated by (s, 0, c))
      const int32_t a = static_cast<int16_t>(q.loop * 0x1000u + (v.bob << 8));
      const float s = sin_s16(a), c = cos_s16(a);
      for (int r = 0; r < 3; ++r)
        m[4 * r + 3] += m[4 * r] * s + m[4 * r + 2] * c;
    }
    mul(m, q.world, m);
    const float v20 = q.maxScale;
    if (const uint32_t bb = (f >> 8) & 3u; bb != 0) {  // (fn_1_9CCE8)
      if (bb == 1) {
        m[0] = 1.f, m[1] = 0.f, m[2] = 0.f, m[4] = 0.f, m[5] = 1.f, m[6] = 0.f, m[8] = 0.f, m[9] = 0.f, m[10] = 1.f;
      } else {
        float e[3];
        eye_of(m, e);
        if (bb == 2)
          rotate_x(m, atan2_s16(e[2], e[1]) - 0x4000);
        else
          rotate_y(m, atan2_s16(e[0], e[2]));
      }
    }
    // the level of detail (the loop's choice of rule)
    const Table& t = p.table[q.table];
    const Lod L{p, m, v.tan};
    uint32_t type = 0, model = kNone;
    float outF = 1.f;
    if ((t.flags & 0x100u) != 0) {
      const uint32_t fx = v.views == 1 ? h.fx[0] : (v.views == 2 ? h.fx[1] : h.fx[2]);
      model = lod_walk(L, t, &p.table[fx], type, outF, 0, v20, true);
    } else if (v.views >= 3 && v.v0 != 0 && (f & 0x200000u) == 0 && (t.flags & 0x40u) == 0) {
      model = lod_walk(L, t, &p.table[h.fx[3]], type, outF, 0, v20, true);
    } else if ((t.flags & 0x41u) != 0) {
      model = lod_walk(L, t, nullptr, type, outF, v.rev, v20, false);
    } else {
      model = lod_79C88(L, t, type, v.rev, v20);
      outF = 1.f;
    }
    if ((f & 0x40000000u) != 0)
      model = h.mineModel;
    if (model >= kSome || model >= p.model.size())
      continue;
    ++cnt.lod;
    const Model& md = p.model[model];
    const float alpha = static_cast<float>(outF * (fadeBase - static_cast<double>(q.fade)));
    if ((f & 0x400u) != 0) {  // (fn_1_9CD6C: a far placement drawn at the far plane, scaled about the eye)
      float c[3];
      point(m, md.centre, c);
      const float r = md.radius * v20;
      float sq = c[0] * c[0];
      sq = c[1] * c[1] + sq;
      sq = c[2] * c[2] + sq;
      const float len = std::sqrt(sq);
      if (len > h.far + r) {
        const float s = (len - r) / len;
        for (float& x : m)
          x *= s;
      }
    }
    {  // (fn_1_54F5C)
      float d[3];
      point(m, md.centre, d);
      float r = md.radius * v20;
      if (d[2] > r)
        continue;
      r = -r;
      bool in4 = true;
      for (int i = 0; i < 4 && in4; ++i) {
        const float* pl = v.planes + 3 * i;
        const float m0 = d[0] * pl[0], m1 = d[1] * pl[1], m2 = d[2] * pl[2];
        in4 = !(m0 + m1 + m2 < r);
      }
      if (!in4)
        continue;
    }
    ++cnt.frustum;
    uint32_t hook = 0;
    for (int i = 0; i < 3; ++i)
      if (v.lights[i] != 0 && ((f >> (25 + i)) & 1u) != 0)
        hook = v.lights[i];
    const uint32_t zOwn = (f & 0x800u) != 0 ? 1u : 0u;
    Draw d{};
    d.place = k, d.model = model, d.alpha = alpha;
    std::memcpy(d.m, m, sizeof m);
    auto put = [&](uint32_t tp, uint32_t a, uint32_t n, uint32_t later, uint32_t bucket, uint32_t one) {
      if (tp == kNone) {
        ++cnt.noTpl;
        return;
      }
      if (n == 0)
        return;
      d.tpl = tp, d.meshFirst = md.firstMesh + a, d.meshN = n, d.later = later, d.bucket = bucket, d.one = one;
      out.push_back(d);
      ++cnt.drawn, cnt.later += later;
    };
    // fn_1_55210 / fn_1_553C4: alpha 1 and no translucent mesh: all now; alpha 1: the opaque now, the translucent queued;
    // else the whole model queued
    auto sorted = [&](uint32_t tp, bool fixed, uint32_t arg) {
      const uint32_t b = fixed ? first + arg : first + bucket_of(m, md.centre, v.inCount, v38, v.clamp, v.K);
      if (alpha == 1.f) {
        if (md.countB == 0)
          put(tp, 0, md.countA, 0, 0, 0);
        else
          put(tp, 0, md.countA, 0, 0, 0), put(tp, md.countA, md.countB, 1, b, 0);
      } else
        put(tp, 0, md.countA + md.countB, 1, b, 0);
    };
    const uint32_t all = md.countA + md.countB;
    if ((f & 0x400000u) != 0) {  // (two passes: depth write off, every mesh; then on, sorted)
      put(tpl_of(hook, 255, 1), 0, all, 0, 0, 0);
      if (v.off == 0)
        v38 = 0.f;
      sorted(tpl_of(hook, 255, 0), v.off != 0, v.underwater);
    } else if ((f & 0x80010u) != 0) {  // (the track: destination alpha 128)
      if (v.off != 0)
        v38 = h.v38Track;
      sorted(tpl_of(hook, 128, zOwn), false, 0);
    } else {
      if (v.off != 0)
        v38 = 0.f;
      const uint32_t tp = tpl_of(hook, 255, zOwn);
      if (md.countB == 0 && (type & 0x18u) != 0 && alpha == 1.f)
        put(tp, 0, all, 0, 0, 1);  // (the one-material run: fn_80077E0C, fn_1_55678)
      else if ((f & 0x200000u) != 0)
        put(tp, 0, all, 0, 0, 0);  // (the sky: fn_1_556B8)
      else if ((t.flags & 0x20u) != 0)
        put(tp, 0, all, 0, 0, 1);  // (fn_80077E7C: no material of its own; the model's first mesh's)
      else
        sorted(tp, false, 0);
    }
  }
}

namespace {
// fn_1_1FC98: the trigger volumes holding the point: each volume's frame as the game made it (the piece carries mtxA after its
// place and rotations: the game's own calls), the point in it as fn_8006E250 puts it (single subtractions, then per axis
// fmadds(m2j, z, fmadds(m1j, y, fmuls(m0j, x)))), against the half-extents times rodata 708 (fmuls)
uint32_t volumes(const Piece& p, const float pos[3]) noexcept {
  uint32_t mask = 0;
  for (const Vol& v : p.vol) {
    if ((v.flags & 0x7FFFFFFFu) == 0)
      continue;
    const float* m = v.m;
    const float d0 = pos[0] - m[3], d1 = pos[1] - m[7], d2 = pos[2] - m[11];
    float l[3];
    for (int c = 0; c < 3; ++c)
      l[c] = std::fma(m[8 + c], d2, std::fma(m[4 + c], d1, m[c] * d0));
    const float s = p.h.volScale;
    if (std::fabs(l[0]) <= s * v.half[0] && std::fabs(l[1]) <= s * v.half[1] && std::fabs(l[2]) <= s * v.half[2])
      mask |= v.flags;
  }
  return mask;
}
uint32_t node_group(const Piece& p, int32_t index) noexcept {
  return index >= 0 && static_cast<uint32_t>(index) < p.nodeGroup.size() ? p.nodeGroup[static_cast<uint32_t>(index)] : 0u;
}
}  // namespace

uint32_t region_mask(const Piece& p, const Region& in, const float eye[3], uint32_t venue, uint32_t course) noexcept {
  if (in.mode != kAt)
    return 0x80000000u;
  uint32_t mask = volumes(p, in.pos);
  if (venue == 4) {  // (fn_1_9C724's water: Big Blue's above / under groups by the eye's height)
    const bool under = (course == 14 && eye[1] < 100.f) || (course == 27 && eye[1] < -401.f);
    if (course == 27)
      mask = (mask & 0x7FFFFFF9u) | (under ? 4u : 2u);
    else
      mask = (mask & 0x7FFFFFCFu) | (under ? 0x10u : 0x20u);
  }
  mask |= in.group | node_group(p, in.index);
  return mask != 0 ? mask : 0x80000000u;
}

}  // namespace aurora::fzr::world
