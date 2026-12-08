// Tests of the undo log's packing behind (undo_behind.cpp, Rollback::PackBehind): the older units packed on the
// packer's thread and unpacked again, byte for byte; a move that asks first (Fetch) and the safety net of a restore
// that does not; the window's refill; what a jump, the final steps, a stop and a log's end do to units with the packer.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <map>

#include "harness.h"
#include "scrub_host.h"
#include "undo_log.h"

namespace
{
using scrub_test::ScrubHost;

// A race of FakeGame's memory under a log that packs behind: each step writes a few hot pages, now and then a page
// never written before, and the generator word; the whole tracked memory kept before the steps asked for.
struct BehindRace
{
  ScrubHost host;
  ModData data;
  Guest g{host, data};
  std::mt19937 rng{20261120};
  u32 first = 0, size = 0;
  u32 poke_mask = 0xFFFFFFFF;  // (small words over a cleared memory: steps the test host's packer zips, Unpack's tests)
  std::map<u32, std::vector<u8>> before;  // the tracked memory before a step, and the generator word after it
  std::map<u32, u32> rng_before;

  BehindRace()
  {
    net::Rollback::Packers(true);  // (as a core's Init leaves it: a test before may have shut a core down)
    FakeGame(host, g, rng);
    first = (MODULE + net::DATA) & ~(net::PAGE - 1);
    size = net::STATE_END - first;
  }
  void Poke(u32 step, u32 salt)
  {
    for (int k = 0; k < 40; ++k)
    {
      const u32 page = k < 30 ? (rng() % 64) : (rng() % (size / net::PAGE));
      g.Write32(first + page * net::PAGE + (rng() % (net::PAGE / 4)) * 4, (rng() ^ salt) & poke_mask);
    }
    g.Write32(net::DOL_RNG, salt + step);
  }
  // steps `from` to `to` - 1 logged and run (SaveStep before each, and before `to`), the moments of `keep` kept, a key
  // every 64 steps with `base`. `fresh`: `from` is saved too (not after a restore, a jump or a key, whose memory is
  // already the moment before `from`: its step runs first, as a practice's next step does)
  void Run(net::Rollback& t, u32 from, u32 to, u32 salt, const std::vector<u32>& keep = {},
           net::Rollback::Moment* base = nullptr, bool fresh = true)
  {
    for (u32 step = from; step < to; ++step)
    {
      if (step != from || fresh)
        t.SaveStep(g, step, step % 2 == 0);  // (every step compared whole: no page found late)
      if (base != nullptr && step % 64 == 0)
        t.KeepKey(g, step, *base);
      if (std::find(keep.begin(), keep.end(), step) != keep.end())
      {
        before[step].assign(g.Ram(first, size), g.Ram(first, size) + size);
        rng_before[step] = g.Read32(net::DOL_RNG);
      }
      Poke(step, salt);
    }
    t.SaveStep(g, to, true);
  }
  bool Is(u32 step) const
  {
    const auto it = before.find(step);
    return it != before.end() && std::memcmp(g.Ram(first, size), it->second.data(), size) == 0 &&
           g.Read32(net::DOL_RNG) == rng_before.at(step);
  }
};
}  // namespace

// A unit's steps packed alone and made again (undo_pack.cpp PackEntries, UnpackEntries): every block in its place and
// order, sorted or not, the generator word, a step missing between others; a broken unit refused.
void TestAUnitPacksAndUnpacksWhole()
{
  ScrubHost host;
  std::mt19937 rng(7);
  std::vector<std::pair<u32, net::Undo>> steps;
  for (u32 step : {64u, 65u, 66u, 68u, 69u, 95u})
  {
    net::Undo entry;
    const u32 blocks = 20 + rng() % 40;
    for (u32 b = 0; b < blocks; ++b)
    {
      std::array<u8, 32> bytes{};
      for (u8& byte : bytes)
        byte = rng() % 3 == 0 ? static_cast<u8>(rng()) : 0;
      entry.blocks.emplace_back((b * 3 + step % 2) * 32, bytes);
    }
    if (step == 68)
      std::swap(entry.blocks[0], entry.blocks[5]);  // (out of order: packed with no XOR)
    entry.scratch.emplace_back(0x40, std::array<u8, 32>{1, 2, 3});
    entry.has_rng = step % 2 == 0;
    entry.rng = {static_cast<u8>(step), 1, 2, 3};
    steps.emplace_back(step, std::move(entry));
  }
  net::PackedUnit p;
  net::PackEntries(host, steps, &p);
  CHECK(!p.bytes.empty() && p.content > 0 && host.packed_with_prefix == steps.size());
  std::vector<std::pair<u32, net::Undo>> back;
  CHECK(net::UnpackEntries(host, p, &back) && back.size() == steps.size());
  for (std::size_t i = 0; i < steps.size() && i < back.size(); ++i)
  {
    const net::Undo &a = steps[i].second, &b = back[i].second;
    CHECK(back[i].first == steps[i].first && a.blocks == b.blocks && a.scratch == b.scratch && a.has_rng == b.has_rng &&
          a.rng == b.rng);
    CHECK(b.blocks.capacity() == b.blocks.size());  // (lists of their own size)
  }
  net::PackedUnit broken = p;
  broken.bytes.resize(broken.bytes.size() / 2);
  CHECK(!net::UnpackEntries(host, broken, &back));
}

// The log's older units are packed on the packer's thread; a move asks for them back (Fetch) and finds the memory
// exactly as it was; a restore that did not ask unpacks them itself (the safety net) and is as exact; the window's
// packed units are unpacked again below a present that went back.
void TestPackingBehindIsExact()
{
  BehindRace r;
  net::Rollback t;
  t.PackBehind(64);
  t.Start(r.g);
  r.Run(t, 0, 600, 0x1000, {100, 130, 300, 540});
  t.SettleBehind();
  net::Rollback::Behind b = t.BehindCounts();
  // units wholly below 600 - 64 - 32 = 504: 0..479 packed (15 units), none with the packer
  CHECK(b.units == 15 && b.packs == 15 && b.flights == 0 && b.packed > 0 && b.flying == 0);
  CHECK(t.Holds().steps == 600 - 480 && t.Oldest() == 0);
  CHECK(r.host.wrong_prefix == 0);
  // near: within the window, nothing to ask for
  CHECK(t.Fetch(r.g, 600, 540));
  // far: asked for, not there at once, there once the packer is done
  CHECK(!t.Fetch(r.g, 600, 100));
  b = t.BehindCounts();
  CHECK(b.asked >= 1 && b.not_ready >= 1);
  t.SettleBehind();
  CHECK(t.Fetch(r.g, 600, 100));
  const u32 asked = t.BehindCounts().asked;
  t.RestoreTo(r.g, 600, 300);
  CHECK(r.Is(300));
  t.RestoreTo(r.g, 300, 130);
  CHECK(r.Is(130));
  CHECK(t.BehindCounts().sync_unpacks == 0 && t.BehindCounts().waits == 0);
  CHECK(t.BehindCounts().asked == asked);
  t.RestoreTo(r.g, 130, 100);
  CHECK(r.Is(100));
  // the log goes on from 100 (another run of its steps); the window below it is unpacked again by the refill
  r.Run(t, 100, 700, 0x2000, {150, 640}, nullptr, false);
  t.SettleBehind();
  b = t.BehindCounts();
  CHECK(b.unpacks >= 3 && b.units > 0);
  // the safety net: a restore deep into packed units with no Fetch
  t.RestoreTo(r.g, 700, 150);
  CHECK(r.Is(150));
  b = t.BehindCounts();
  CHECK(b.sync_unpacks > 0);
  CHECK(r.host.wrong_prefix == 0);
  t.Stop();
}

// A jump by a key into packed history, the final steps, a stop with units with the packer, a log gone with jobs
// still queued: the units cut, dropped and let go as they say, and the restores still exact.
void TestPackingBehindThroughJumps()
{
  BehindRace r;
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    t.KeepWatching();
    net::Rollback::Moment base;
    t.Keep(r.g, &base);
    r.Run(t, 0, 640, 0x3000, {200, 250, 256, 450}, &base);
    t.SettleBehind();
    CHECK(t.BehindCounts().units == 17);  // (below 640 - 96 = 544)
    // a jump back by the key of 256, into a packed unit cut there: steps 256 on go, those below stay
    t.TakeKey(r.g, t, 256, base);
    CHECK(r.Is(256));
    t.Rebase(r.g, 256, true);
    CHECK(t.BehindCounts().units == 8);  // (0..255)
    CHECK(!t.Fetch(r.g, 256, 200));
    t.SettleBehind();
    CHECK(t.Fetch(r.g, 256, 200));
    t.RestoreTo(r.g, 256, 250);
    CHECK(r.Is(250));
    t.RestoreTo(r.g, 250, 200);
    CHECK(r.Is(200));
    // the steps below 96 are final: their units go; the log no longer reaches them
    t.Final(96);
    CHECK(t.Oldest() == 96);
    t.SettleBehind();
    const net::Rollback::Behind b = t.BehindCounts();
    CHECK(b.sync_unpacks == 0 && b.waits == 0);
    // on from 200, and a jump forwards with nothing below kept: every unit dropped
    r.Run(t, 200, 520, 0x4000, {450}, &base, false);
    t.TakeKey(r.g, t, 448, base);
    t.Rebase(r.g, 448, false);
    CHECK(t.BehindCounts().units == 0 && t.BehindCounts().flights == 0 && t.Oldest() == 448);
    // a stop with jobs not yet done, and a start again
    r.Run(t, 448, 700, 0x5000, {}, nullptr, false);
    t.Stop();
    CHECK(t.BehindCounts().flights == 0 && t.BehindCounts().units == 0);
    t.Start(r.g);
    r.Run(t, 700, 900, 0x6000, {720});
    t.SettleBehind();
    CHECK(t.BehindCounts().units > 0);
    CHECK(t.Fetch(r.g, 900, 720) || (t.SettleBehind(), t.Fetch(r.g, 900, 720)));
    t.RestoreTo(r.g, 900, 720);
    CHECK(r.Is(720));
    // gone with jobs queued (the next log's settle waits for the packer: the host stays until it is done)
    r.Run(t, 720, 900, 0x7000, {}, nullptr, false);
  }
  net::Rollback after;
  after.PackBehind(64);
  after.Start(r.g);
  after.SaveStep(r.g, 0, true);
  after.SettleBehind();
  after.Stop();
  CHECK(r.host.wrong_prefix == 0);
}

// The packer off (the core's end): a unit sent comes back as it went and stays plain, nothing more is sent until the
// next Start, and the log restores as ever.
void TestPackingBehindWhenThePackerIsOff()
{
  BehindRace r;
  net::Rollback t;
  t.PackBehind(64);
  t.Start(r.g);
  net::Rollback::Packers(false);
  r.Run(t, 0, 300, 0x8000, {40});
  t.SettleBehind();
  r.Run(t, 300, 400, 0x9000, {}, nullptr, false);
  t.SettleBehind();
  const net::Rollback::Behind b = t.BehindCounts();
  CHECK(b.units == 0 && b.flights == 0 && b.packs == 1 && t.Holds().steps == 400);
  t.RestoreTo(r.g, 400, 40);
  CHECK(r.Is(40));
  net::Rollback::Packers(true);
  t.Stop();
  t.Start(r.g);
  r.Run(t, 0, 300, 0xA000);
  t.SettleBehind();
  CHECK(t.BehindCounts().units > 0);
  t.Stop();
}

// A move that waits for its units (the practice's picture standing: the step before the present run again each frame,
// asking each time) finds them back: a unit it asked for is not packed again at once below the window.
void TestAMoveFindsItsUnitsBack()
{
  BehindRace r;
  net::Rollback t;
  t.PackBehind(64);
  t.Start(r.g);
  r.Run(t, 0, 600, 0xB000, {120});
  t.SettleBehind();
  bool there = false;
  for (int frame = 0; frame < 6 && !there; ++frame)
  {
    there = t.Fetch(r.g, 600, 120);
    t.RestoreTo(r.g, 600, 599);  // (the moment the memory is at, shown again: its step run again)
    r.Poke(599, 0xB000);
    t.SaveStep(r.g, 600, true);
    t.SettleBehind();
  }
  CHECK(there);
  t.RestoreTo(r.g, 600, 120);
  CHECK(r.Is(120));
  CHECK(t.BehindCounts().sync_unpacks == 0 && t.BehindCounts().waits == 0);
  t.Stop();
}

// A unit that would not unpack (a broken host's unpack; never seen with zstd's lossless bytes): the log no longer
// reaches below the unit's end and holds nothing below it, and a restore asked for below it goes to the oldest step the
// log holds whole and says so (RestoreTo false), never to a part of the moment asked for. On the packer's thread (a
// move's Fetch) and on the log's own (the safety net).
void TestAUnitThatWouldNotUnpack()
{
  BehindRace r;
  std::memset(r.g.Ram(r.first, r.size), 0, r.size);
  r.poke_mask = 0xFF;
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 600, 0xC000, {100, 224, 300});
    t.SettleBehind();
    CHECK(t.BehindCounts().units == 15 && t.Oldest() == 0);
    // the packer's: unit 192 (steps 192 to 223) refuses, asked for by a move
    r.host.refuse_from = 192, r.host.refuse_to = 224;
    CHECK(!t.Fetch(r.g, 600, 100));
    t.SettleBehind();
    CHECK(r.host.refused > 0);
    CHECK(t.Oldest() == 224 && t.BehindCounts().units == 0 && t.BehindCounts().flights == 0);
    CHECK(t.Holds().steps == 600 - 224);  // (the units below it gone, those above unpacked: nothing below 224 held)
    CHECK(!t.RestoreTo(r.g, 600, 100));
    CHECK(r.Is(224));
    // on from there, whole
    r.host.refuse_from = 0, r.host.refuse_to = 0;
    r.Run(t, 224, 400, 0xD000, {300}, nullptr, false);
    CHECK(t.RestoreTo(r.g, 400, 300));
    CHECK(r.Is(300));
    t.Stop();
  }
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 600, 0xE000, {100, 480});
    t.SettleBehind();
    CHECK(t.BehindCounts().units == 15);
    // the safety net's (no Fetch): every packed unit refuses
    r.host.refused = 0, r.host.refuse_from = 0, r.host.refuse_to = 0xFFFFFFFF;
    CHECK(!t.RestoreTo(r.g, 600, 100));
    CHECK(r.host.refused > 0 && t.Oldest() == 480 && t.BehindCounts().units == 0);
    CHECK(r.Is(480));
    r.host.refuse_to = 0;
    t.Stop();
  }
}

// A core's Shutdown (port/native: a race of the menu's over, OnlineOver) leaves the packer on: a log after it (the menu's
// drive) packs behind. Only the process's end (ProcessEnd) turns it off. (Until 2026-11-20 Shutdown did, and the drive's
// first job came back refused, nothing more packed.)
void TestTheDrivePacksAfterARacesEnd()
{
  BehindRace r;
  static ScrubHost core_host;  // (the core keeps its host for its log after Shutdown: one that outlives the test)
  Init(core_host, Options{});
  Shutdown();
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 300, 0xF000, {40});
    t.SettleBehind();
    CHECK(t.BehindCounts().units > 0 && t.BehindCounts().packs == t.BehindCounts().units);
    t.RestoreTo(r.g, 300, 40);
    CHECK(r.Is(40));
    t.Stop();
  }
  ProcessEnd();
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 300, 0xF100);
    t.SettleBehind();
    CHECK(t.BehindCounts().units == 0);  // (refused: the process's end)
    t.Stop();
  }
  net::Rollback::Packers(true);
}

// The packer's and the freer's threads did not start (rollback.cpp, undo_behind.cpp StartApart false; here
// Rollback::TestThreadless): a log that packs behind keeps its entries plain and restores exactly, nothing waits for a
// thread that is not there (a settle, a Fetch, a restore), and a big stopped log is freed where it stops.
void TestThePackerAndTheFreerWithNoThread()
{
  BehindRace r;
  net::Rollback::WaitFreed();
  net::Rollback::TestThreadless(true);
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 600, 0x11000, {40, 300});
    t.SettleBehind();
    const net::Rollback::Behind b = t.BehindCounts();
    CHECK(b.units == 0 && b.flights == 0 && t.Holds().steps == 600);
    CHECK(t.Fetch(r.g, 600, 40));
    CHECK(t.RestoreTo(r.g, 600, 300));
    CHECK(r.Is(300));
    CHECK(t.RestoreTo(r.g, 300, 40));
    CHECK(r.Is(40));
    t.Stop();
  }
  {
    // every byte of the tracked memory changed every step: a log of 64 MiB or more, freed where it stops (a game of its
    // own: the memory written over is no game's after it)
    BehindRace big;
    net::Rollback t;
    t.Start(big.g);
    for (u32 step = 0; step < 5; ++step)
    {
      t.SaveStep(big.g, step, true);
      std::memset(big.g.Ram(big.first, big.size), static_cast<int>(0x11 * (step + 1)), big.size);
    }
    t.SaveStep(big.g, 5, true);
    CHECK(t.LogBytes() >= (64u << 20));
    t.Stop();
    CHECK(net::Rollback::Freeing() == 0);
  }
  net::Rollback::TestThreadless(false);
  net::Rollback::Packers(true);
  {
    net::Rollback t;
    t.PackBehind(64);
    t.Start(r.g);
    r.Run(t, 0, 300, 0x12000);
    t.SettleBehind();
    CHECK(t.BehindCounts().units > 0);  // (on its thread again)
    t.Stop();
  }
}
