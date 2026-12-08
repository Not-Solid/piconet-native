// net_update.cpp: the program's updates through Velopack's C library, its files fetched by net_feed (net_update.h says
// what and why).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "net_update.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
void Why(char* why, std::size_t n, const char* text)
{
  if (why && n)
    std::snprintf(why, n, "%s", text ? text : "");
}
}  // namespace

#if defined(_WIN32) || defined(__linux__)
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#endif

#include <string>
#include <vector>

#include "Velopack.h"
#include "net_feed.h"

#if defined(_WIN32)
namespace
{
constexpr char kLibrary[] = "velopack_libc.dll";   // (the import library's name for it: lib/velopack_libc_win_x64_msvc.dll)
void Nap(int ms) { Sleep(static_cast<DWORD>(ms)); }
}  // namespace
#else
// Linux: no delay-loaded import there, so the library's calls go through pointers found once it is loaded (Load), by
// their names: velopack_libc.so is lib/velopack_libc_linux_x64_gnu.so of the same release, beside the program
namespace
{
constexpr char kLibrary[] = "velopack_libc.so";
void Nap(int ms)
{
  timespec t{ms / 1000, static_cast<long>(ms % 1000) * 1000000L};
  nanosleep(&t, nullptr);
}
int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
#define VPKC_CALLS(X)                                                                                                    \
  X(vpkc_get_last_error) X(vpkc_source_report_progress) X(vpkc_new_source_custom_callback)                             \
  X(vpkc_new_update_manager_with_source) X(vpkc_get_app_id) X(vpkc_get_current_version) X(vpkc_update_pending_restart) \
  X(vpkc_free_update_info) X(vpkc_check_for_updates) X(vpkc_download_updates) X(vpkc_wait_exit_then_apply_updates)
struct Calls
{
#define VPKC_FIELD(name) decltype(&::name) f_##name = nullptr;
  VPKC_CALLS(VPKC_FIELD)
#undef VPKC_FIELD
};
Calls V;
}  // namespace
#define vpkc_get_last_error V.f_vpkc_get_last_error
#define vpkc_source_report_progress V.f_vpkc_source_report_progress
#define vpkc_new_source_custom_callback V.f_vpkc_new_source_custom_callback
#define vpkc_new_update_manager_with_source V.f_vpkc_new_update_manager_with_source
#define vpkc_get_app_id V.f_vpkc_get_app_id
#define vpkc_get_current_version V.f_vpkc_get_current_version
#define vpkc_update_pending_restart V.f_vpkc_update_pending_restart
#define vpkc_free_update_info V.f_vpkc_free_update_info
#define vpkc_check_for_updates V.f_vpkc_check_for_updates
#define vpkc_download_updates V.f_vpkc_download_updates
#define vpkc_wait_exit_then_apply_updates V.f_vpkc_wait_exit_then_apply_updates
#endif

namespace
{

// Everything of this unit lives in one object that is made once and never freed: the program's end (app_update.c's
// atexit) calls net_update_apply while the updates' thread may still be inside a call here, so nothing of it may be
// destroyed at exit (README-rollback.md's rule for exit-time code, kept here too).
struct State
{
  std::string feed, agent;
  const int* hold = nullptr;
  const int* stop = nullptr;
  vpkc_update_source_t* source = nullptr;
  vpkc_update_manager_t* manager = nullptr;
  vpkc_update_info_t* update = nullptr;   // the last look's (kept: the apply's package is its)
  vpkc_asset_t* pending = nullptr;        // a package from an earlier run
  // the running download (the updates' thread; the counts atomically for net_update_progress)
  std::string why;                        // our own fetch's last failure
  int deltas = 0, full = 0;
  uint64_t fetched = 0;
  bool fetch_failed = false;              // our fetch gave up (the network): its part stays, the next look goes on from it
  std::vector<std::string> parts;         // the files this download wrote (Velopack's names for them in packages\)
  uint64_t before = 0, now = 0, total = 0;   // (atomics: bytes of the files done, of the running one, to fetch in all)
};
State* g = nullptr;

int Flag(const int* p) { return p ? __atomic_load_n(p, __ATOMIC_ACQUIRE) : 0; }

std::string LastError()
{
  char buf[1024] = "";
  vpkc_get_last_error(buf, sizeof buf);
  return buf;
}

// ---- Velopack's source of files: ours (net_feed.h)
char* OnFeed(void*, const char* name)
{
  // (the feed file's name is the library's: releases.CHANNEL.json, the channel sq.version's)
  char why[512] = "";
  char* text = nullptr;
  if (!net_feed_plain_name(name, ".json"))
    g->why = std::string("a feed file named ") + (name ? name : "(nothing)") + " is not fetched";
  else if (net_feed_text(g->feed.c_str(), name, g->agent.c_str(), &text, why, sizeof why) != 0)
    g->why = why;
  // (never a null answer: no feed is an empty text, which the library refuses as no JSON)
  return text ? text : static_cast<char*>(std::calloc(1, 1));
}
void OnFeedFree(void*, char* text) { std::free(text); }

bool OnDownload(void*, const vpkc_asset_t* asset, const char* path, size_t progress)
{
  if (!asset || !asset->FileName || !path)
    return g->why = "Velopack asked for a download without a name", false;
  // the name is the feed's word: only a plain package name is joined to the feed (the library writes it in packages\)
  if (!net_feed_plain_name(asset->FileName, ".nupkg"))
    return g->why = std::string("the feed names a package ") + asset->FileName + ": not fetched", false;
  const bool delta = asset->Type && !_stricmp(asset->Type, "Delta");
  if (!delta && g->deltas)   // (the full package after deltas that could not be used: its bytes come on top)
    __atomic_store_n(&g->total, __atomic_load_n(&g->total, __ATOMIC_ACQUIRE) + asset->Size, __ATOMIC_RELEASE);
  g->parts.push_back(path);
  char why[512] = "";
  for (int again = 0;;)
  {
    // a race runs: the download waits for its end (nothing on the network meanwhile), then goes on from its part
    while (Flag(g->hold) && !Flag(g->stop))
      Nap(250);
    if (Flag(g->stop))
      return g->why = "the program ends", false;
    const int r = net_feed_fetch(g->feed.c_str(), asset->FileName, path, g->agent.c_str(), g->hold, &g->now, why, sizeof why);
    if (r == 1)
      continue;
    if (r < 0)
      return g->fetch_failed = true, g->why = why, false;
    // another size than the feed says: a part from before that was not this package's; once more from nothing, then
    // refused (the checksum is Velopack's to check: this is only the part's own fault)
    const uint64_t size = __atomic_load_n(&g->now, __ATOMIC_ACQUIRE);
    if (size == asset->Size)
      break;
    std::remove(path);
    if (again++)
    {
      std::snprintf(why, sizeof why, "%s has %llu bytes, the feed says %llu", asset->FileName, static_cast<unsigned long long>(size),
                    static_cast<unsigned long long>(asset->Size));
      return g->why = why, false;
    }
  }
  const uint64_t got = __atomic_exchange_n(&g->now, 0, __ATOMIC_ACQ_REL);
  __atomic_store_n(&g->before, __atomic_load_n(&g->before, __ATOMIC_ACQUIRE) + got, __ATOMIC_RELEASE);
  g->fetched += got;
  delta ? ++g->deltas : ++g->full;
  vpkc_source_report_progress(progress, 100);
  return true;
}

void Text(char* out, std::size_t n, const char* s) { std::snprintf(out, n, "%s", s ? s : ""); }

void Found(net_update_found* out, const vpkc_asset_t* full, const vpkc_update_info_t* u)
{
  std::memset(out, 0, sizeof *out);
  Text(out->version, sizeof out->version, full->Version);
  Text(out->file, sizeof out->file, full->FileName);
  out->full_size = full->Size;
  if (!u || !u->BaseRelease || !u->DeltasToTarget)
    return;
  Text(out->base, sizeof out->base, u->BaseRelease->Version);
  for (std::size_t i = 0; i < u->DeltasToTargetCount; i++)
    if (u->DeltasToTarget[i])
      out->deltas++, out->delta_size += u->DeltasToTarget[i]->Size;
}

// the library beside the program, by its full path (never another folder's); the delay-loaded import then finds it
#if defined(_WIN32)
bool Load(char* why, std::size_t n)
{
  wchar_t path[1200];
  const DWORD k = GetModuleFileNameW(nullptr, path, 1100);
  if (!k || k >= 1100)
    return Why(why, n, "the program's own path is not read"), false;
  wchar_t* slash = wcsrchr(path, L'\\');
  if (!slash)
    return Why(why, n, "the program's own path has no folder"), false;
  MultiByteToWideChar(CP_UTF8, 0, kLibrary, -1, slash + 1, 64);
  if (LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
    return true;
  char text[160];
  std::snprintf(text, sizeof text, "%s is not beside the program (error %lu)", kLibrary, static_cast<unsigned long>(GetLastError()));
  return Why(why, n, text), false;
}
#else
// (Linux) dlopen of the library beside the program (RTLD_LOCAL: its names stay its own), then each call by its name
bool Load(char* why, std::size_t n)
{
  char path[1200];
  const ssize_t k = readlink("/proc/self/exe", path, 1100);
  if (k <= 0 || k >= 1100)
    return Why(why, n, "the program's own path is not read"), false;
  path[k] = 0;
  char* slash = std::strrchr(path, '/');
  if (!slash)
    return Why(why, n, "the program's own path has no folder"), false;
  std::snprintf(slash + 1, sizeof path - static_cast<std::size_t>(slash + 1 - path), "%s", kLibrary);
  void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  char text[600];
  if (!lib)
  {
    const char* e = dlerror();
    std::snprintf(text, sizeof text, "%s is not beside the program (%s)", kLibrary, e ? e : "dlopen");
    return Why(why, n, text), false;
  }
#define VPKC_LOAD(name)                                                                                                  \
  if (!(V.f_##name = reinterpret_cast<decltype(V.f_##name)>(dlsym(lib, #name))))                                                 \
  {                                                                                                                      \
    std::snprintf(text, sizeof text, "%s has no %s", kLibrary, #name);                                                   \
    return Why(why, n, text), false;                                                                                     \
  }
  VPKC_CALLS(VPKC_LOAD)
#undef VPKC_LOAD
  return true;
}
#endif
}  // namespace

extern "C" int net_update_open(const char* feed, const net_update_where* w, const char* agent, const int* hold, const int* stop,
                               char* said, size_t said_n, char* why, size_t n)
{
  Why(said, said_n, "");
  if (g)
    return Why(why, n, "opened before"), -1;
  if (!Load(why, n))
    return -1;
  State* s = new State;
  s->feed = feed, s->agent = agent ? agent : "", s->hold = hold, s->stop = stop;
  g = s;
  // (no vpkc_set_logger: the library logs only once vpkc_app_run has run, which is Velopack's own start hook and
  // apply-at-start, not used here: app_install.h answers the hooks, the apply is at the program's end)
  s->source = vpkc_new_source_custom_callback(&OnFeed, &OnFeedFree, &OnDownload, nullptr);
  if (!s->source)
    return Why(why, n, ("Velopack made no source: " + LastError()).c_str()), -1;
  vpkc_locator_config_t where;
  std::memset(&where, 0, sizeof where);
  where.RootAppDir = const_cast<char*>(w->root), where.UpdateExePath = const_cast<char*>(w->update_exe);
  where.PackagesDir = const_cast<char*>(w->packages), where.ManifestPath = const_cast<char*>(w->manifest);
  where.CurrentBinaryDir = const_cast<char*>(w->current), where.IsPortable = w->portable != 0;
  if (!vpkc_new_update_manager_with_source(s->source, nullptr, &where, &s->manager) || !s->manager)
  {
    s->manager = nullptr;
    return Why(why, n, ("Velopack does not read this copy: " + LastError()).c_str()), -1;
  }
  char id[128] = "", version[64] = "";
  vpkc_get_app_id(s->manager, id, sizeof id);
  vpkc_get_current_version(s->manager, version, sizeof version);
  if (said && said_n)
    std::snprintf(said, said_n, "%s %s", id, version);
  return 0;
}

extern "C" int net_update_pending(net_update_found* out)
{
  std::memset(out, 0, sizeof *out);
  if (!g || !g->manager)
    return 0;
  vpkc_asset_t* a = nullptr;
  if (!vpkc_update_pending_restart(g->manager, &a) || !a)
    return 0;
  g->pending = a;
  Found(out, a, nullptr);
  return 1;
}

extern "C" int net_update_look(net_update_found* out, char* why, size_t n)
{
  std::memset(out, 0, sizeof *out);
  if (!g || !g->manager)
    return Why(why, n, "not opened"), -1;
  if (g->update)
    vpkc_free_update_info(g->update), g->update = nullptr;
  g->why.clear();
  vpkc_update_info_t* u = nullptr;
  const vpkc_update_check_t r = vpkc_check_for_updates(g->manager, &u);
  if (r == UPDATE_ERROR)
    return Why(why, n, (g->why.empty() ? LastError() : g->why).c_str()), -1;
  if (r != UPDATE_AVAILABLE || !u || !u->TargetFullRelease)
  {
    if (u)
      vpkc_free_update_info(u);
    return 0;   // (up to date, or a feed with no package yet)
  }
  g->update = u;
  Found(out, u->TargetFullRelease, u);
  __atomic_store_n(&g->before, 0, __ATOMIC_RELEASE), __atomic_store_n(&g->now, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&g->total, out->deltas ? out->delta_size : out->full_size, __ATOMIC_RELEASE);
  return 1;
}

extern "C" int net_update_download(net_update_done* done, char* why, size_t n)
{
  std::memset(done, 0, sizeof *done);
  if (!g || !g->manager || !g->update)
    return Why(why, n, "no look before"), -1;
  g->why.clear();
  g->deltas = g->full = 0, g->fetched = 0, g->fetch_failed = false;
  g->parts.clear();
  const bool ok = vpkc_download_updates(g->manager, g->update, nullptr, nullptr);
  done->deltas = g->deltas, done->full = g->full, done->bytes = g->fetched;
  // What this download wrote and Velopack left behind is removed, so that no later fetch goes on from it: a file
  // Velopack refused (its checksum, a delta that did not patch) would be taken for a finished part again and again.
  // Kept only where going on from the part is right: the program ends mid-download, or our own fetch gave up.
  // (Only names ending .partial, Velopack 1.2.161's for a file not yet checked: never a finished package.)
  if (ok || !(Flag(g->stop) || g->fetch_failed))
    for (const std::string& part : g->parts)
      if (part.size() > 8 && part.compare(part.size() - 8, 8, ".partial") == 0)
        std::remove(part.c_str());
  if (ok)
    return 1;
  if (Flag(g->stop))
    return 0;
  // our fetch's reason first; else the library's own
  return Why(why, n, (g->why.empty() ? LastError() : g->why).c_str()), -1;
}

extern "C" int net_update_apply(int silent, int restart, char* why, size_t n)
{
  if (!g || !g->manager)
    return Why(why, n, "not opened"), -1;
  vpkc_asset_t* a = g->update && g->update->TargetFullRelease ? g->update->TargetFullRelease : g->pending;
  if (!a)
    return Why(why, n, "no package ready"), -1;
  if (!vpkc_wait_exit_then_apply_updates(g->manager, a, silent != 0, restart != 0, nullptr, 0))
    return Why(why, n, LastError().c_str()), -1;
  return 0;
}

extern "C" void net_update_progress(uint64_t* have, uint64_t* total)
{
  *have = *total = 0;
  if (!g)
    return;
  *have = __atomic_load_n(&g->before, __ATOMIC_ACQUIRE) + __atomic_load_n(&g->now, __ATOMIC_ACQUIRE);
  *total = __atomic_load_n(&g->total, __ATOMIC_ACQUIRE);
}

#else   // ---- another system: no Velopack package there yet

extern "C" int net_update_open(const char*, const net_update_where*, const char*, const int*, const int*, char* said,
                               size_t said_n, char* why, size_t n)
{
  Why(said, said_n, "");
  return Why(why, n, "Velopack's library is in the Windows and Linux programs only"), -1;
}
extern "C" int net_update_pending(net_update_found* out) { return std::memset(out, 0, sizeof *out), 0; }
extern "C" int net_update_look(net_update_found* out, char* why, size_t n)
{
  return std::memset(out, 0, sizeof *out), Why(why, n, "not opened"), -1;
}
extern "C" int net_update_download(net_update_done* done, char* why, size_t n)
{
  return std::memset(done, 0, sizeof *done), Why(why, n, "not opened"), -1;
}
extern "C" int net_update_apply(int, int, char* why, size_t n) { return Why(why, n, "not opened"), -1; }
extern "C" void net_update_progress(uint64_t* have, uint64_t* total) { *have = *total = 0; }

#endif
