// The undo log's guard (undo_log.cpp): pages of the tracked memory made read-only, so that the first write to each, on
// any thread, is a fault the guard's handler catches. The handler notes the page as written, makes it writable again
// and lets the write go on. The undo log then compares only the pages it watches and those written, and no longer
// compares the whole memory twice in a rollback frame to find first writes.
//
// GUARDS guards per process, each over a memory of its own and named by its number (`id`): 0, the default, the game's
// memory's; 1 a memory only one other thread writes (the replay's front edge in its own arena, scrub_front.cpp). The
// handler is the process's and asks every guard. It is safe on any thread and inside a signal handler: it
// reads and sets atomic bits of fixed arrays and calls the system's page protection, nothing else.
// Other handlers of the same faults (the emulator's own, for its JIT's fast memory) are chained, whichever was
// installed first: a fault that is not on a page this guard protects goes on to them untouched.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "fzgx/host.h"

namespace fzgx::net::guard
{
constexpr u32 GUARD_PAGE = 0x1000;
constexpr u32 MOST_PAGES = 8192;  // 32 MiB: the tracked memory is 18.6 MiB
constexpr int GUARDS = 2;

// Starts a guard over `bytes` (whole pages) from `base`, with no page protected yet: the handler installed (or put
// back in front, if another was installed after it). False, with the reason, when it cannot be: the memory is not
// page-aligned, too large, the system's pages are not 4 KiB, the handler is refused. A guard already on is ended first.
bool Begin(u8* base, std::size_t bytes, std::string* why, int id = 0);
// The page `page` (an index from base) read-only, and guarded from now on. False when the system refuses.
bool Protect(u32 page, int id = 0);
// The page writable again, and no longer guarded (the undo log compares it at every step from now on).
void Open(u32 page, int id = 0);
// The guarded pages written since the last call, in order, each opened by its first write: into `pages`.
void TakeWritten(std::vector<u32>* pages, int id = 0);
// Every guarded page writable again and nothing guarded; the handler stays, and passes every fault on.
void End(int id = 0);
// The guarded memory is gone (the emulator let it go): nothing guarded from now on, and no page's protection touched,
// for its addresses may be another allocation's by now. The handler stays, and passes every fault on. End after it
// does nothing.
void Abandon(int id = 0);
// Whether a guard is on, the faults it has caught since Begin, and the pages it guards now (protected, not yet
// opened; it counts them: tests, Debug::undo_trace).
bool Active(int id = 0);
u64 Faults(int id = 0);
u32 Guarded(int id = 0);
// The faults caught on another thread than the one that called Begin (the game's), since Begin, and the first few
// pages they were on (at most `most` into `pages`; the count of pages given back).
u64 OtherThreadFaults(int id = 0);
u32 OtherThreadPages(u32* pages, u32 most, int id = 0);
// A write fault at `address`, asked by a host whose own handler comes before the guard's (the native program's
// workers give a job up on any fault in their arena): true, a guard caught it (the page noted and opened) and the
// write may go on.
bool OwnFault(const void* address);
// Diagnosis counts since the process began (the native program's app_kdiag.cpp prints them; nothing reads them for a
// decision): the handler's calls (every write fault the system hands it, and OwnFault's), those a guard caught, the
// time inside it, and the system's page protection calls (the handler's and Protect / Open / End's) with their time.
struct Counts
{
  u64 calls, caught, ns, protects, protect_ns;
};
Counts GetCounts();
}  // namespace fzgx::net::guard
