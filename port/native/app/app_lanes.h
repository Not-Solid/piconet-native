// app_lanes.h: the machines' task on several cores ("lanes") for per-machine rollback's batch (app_partial.cpp), and
// the audit that says what the batch's jobs share in game memory. handbook/sim.md "Lanes" is the page; the batch on
// lanes itself is app_partial.cpp's ("Lanes"), this file its threads.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#ifndef APP_LANES_H
#define APP_LANES_H
#include <cstdint>
#include <functional>
#include <string>

namespace lanes
{
// ---- the audit (a measuring build, FASTBUILD_SIM_DEFS=-DSIM_MEM_AUDIT, run with APP_LANE_AUDIT=1) ----
// Every access of main memory and the data window by a batch's jobs on the game's thread, word by word: a job that
// reads a word an earlier job of the batch wrote, writes a word an earlier one read or wrote. Such a pair would see
// another order on lanes. The locked cache's scratch is the record's (app_partial.cpp); the sim's stacks are each
// lane's own. The stop says each pair's words, places (the accesses' pcs) and counts.
bool AuditOn();
// a batch's run starts: its jobs' machines (for the report); `node_word` the manager's node word the runner writes
// before each job (a read of it is counted); `owned` each machine's records (a write elsewhere, a read of another
// machine's, is reported)
struct Owned
{
  uint32_t address, size, machine;
};
void AuditBatch(uint32_t jobs, const uint32_t* machine, uint32_t node_word, const Owned* owned, uint32_t owned_n);
void AuditJob(int k);  // the job running on the game's thread (-1: none)
void AuditPutBack(int k);  // job k put back (counted, and whether an earlier job of the batch wrote into its machine)
// the stop's lines; `name` names a guest address (a machine's record and offset, a section and offset)
void AuditReport(const std::function<std::string(uint32_t)>& name);

// ---- the threads ----
// Run: work(lane, arg) on `n` lanes at once, lane 0 the calling thread and lanes 1..n-1 helper threads (made at their
// first use and kept); it returns once every lane's work has returned. Between runs a helper sleeps on a condition
// variable (no spin, no poll): the owner's rule for idle threads. n is at most MOST.
constexpr unsigned MOST = 8;
void Run(unsigned n, void (*work)(unsigned lane, void* arg), void* arg);
// the hardware threads this process may use
unsigned Usable();
// since the process began: runs, the helpers' time from the wake to their work's start (ns, summed over helpers), the
// helpers' time working (ns: a helper works or sleeps, so this is their CPU time), the caller's wait for the last helper
struct Times
{
  uint64_t runs, wake_ns, busy_ns, wait_ns;
};
Times Took();
}  // namespace lanes
#endif
