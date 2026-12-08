// app_dialog.cpp: the system's dialog to choose a folder or a file (Options' STORAGE page, "Browse..."; the Garage's
// emblem imports, app_import.c) or a place to save one (Time Attack's EXPORT GHOST, app_menu.c), through
// SDL3's SDL_ShowOpenFolderDialog / SDL_ShowOpenFileDialog / SDL_ShowSaveFileDialog (the SDL aurora-present loads; its address looked up, as
// app_input.c binds SDL). A host unit (README-windows.md "Calls"): SDL calls the callback with the system's
// convention, which a host unit's functions keep, and the program's units call in through APP_PATHS_ABI's functions.
// The dialog runs on SDL's own thread (Windows) or the desktop portal; the answer is kept here and taken by the menu's
// frame (app_dialog_take). Only a player's press opens one: it takes the focus (tests never press Browse).
// The thread it is called on (2026-11-17, SDL 3.4.20's src/dialog): SDL says "call it only from the main thread". The
// callers are the game's thread (the menu's frame, the first start's disc screen). On Windows SDL_ShowOpenFileDialog
// only copies its arguments and starts a thread of its own for the system's dialog (SDL_windowsdialog.c ShowFileDialog:
// SDL_CreateThread), so any thread may call it. On Linux it may talk to the desktop portal over SDL's D-Bus session
// connection, the one SDL's event pump on Aurora's thread reads (SDL_DBus_PumpEvents), add a D-Bus filter and match
// there, and set a hint callback: the same hazard as SDL's message box from a second thread. So on Linux, once SDL's
// video is up, the call is handed to SDL's main thread (Aurora's) with SDL_RunOnMainThread, not waited for, as
// app_window_sdl.c's calls are; the answer comes back through Answer as before.
// Linux before Aurora (the first start's disc screen, 2026-11-20): SDL is aurora-present's, loaded early (app_setup.c
// sdl_early) with its events started on the game's thread (the gamepads', or here), so that thread is SDL's main thread
// until Aurora starts SDL's video on its own: the dialog is asked here, and app_dialog_pump runs SDL's pump while it is
// open (the portal's answer is a D-Bus signal SDL's pump reads). SDL's choice: the desktop portal, else zenity. When
// SDL has none (its answer an error), kdialog on PATH is asked, a process of its own whose output is the file.
// SDL's symbols are aurora-present's (linked into it, loaded RTLD_LOCAL): looked up in that library (app_sound_library),
// not the global scope (until 2026-11-20 a Linux dialog never found SDL: "no dialog" whatever the desktop).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "app_paths.h"

// DIALOG_ABI: the convention of this unit's own functions (app_dialog_open, _take, _describe). Its callers are the
// program's C units, and winabi.py's rewrite gives their calls to a name outside its table (this unit is compiled
// outside it, fastbuild.py APP_CXX) Windows' convention: so Windows' convention here too (until 2026-11-20 sysv_abi,
// which read the arguments from the wrong registers: a hidden run's would-ask line ended the program, exit 9).
#if defined(_WIN32)
#include <windows.h>
#define DIALOG_ABI
#else
#include <dlfcn.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#define DIALOG_ABI
extern "C" const char* app_sound_library;   // (app_main.c: the library that carries SDL3, aurora-present)
extern "C" char** environ;
#endif

namespace
{
struct Filter
{
  const char* name;
  const char* pattern;
};
using Callback = void (*)(void* user, const char* const* files, int filter);
using FolderDialog = void (*)(Callback, void* user, void* window, const char* start, bool many);
using FileDialog = void (*)(Callback, void* user, void* window, const Filter* filters, int nfilters, const char* start, bool many);
using SaveDialog = void (*)(Callback, void* user, void* window, const Filter* filters, int nfilters, const char* start);

std::mutex s_lock;
int s_state = 0;        // 0 none, 1 open, 2 chosen, 3 closed with nothing
std::string s_chosen;   // UTF-8
std::atomic<unsigned> s_ask{0};
std::atomic<bool> s_pump{false};   // (Linux) SDL's pump is this program's to run while the dialog is open
#if !defined(_WIN32)
void Fallback(unsigned ask);       // (below: kdialog when SDL has no dialog)
#endif

void* Sdl(const char* name)
{
#if defined(_WIN32)
  HMODULE m = GetModuleHandleA("SDL3.dll");   // (aurora-present.dll's; before Aurora the first start loads it: app_setup.c)
  return m ? reinterpret_cast<void*>(GetProcAddress(m, name)) : nullptr;
#else
  void* f = nullptr;
  if (app_sound_library && *app_sound_library)
    if (void* lib = dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD))
      f = dlsym(lib, name);
  if (!f)
    f = dlsym(RTLD_DEFAULT, name);
  if (!f)
    if (void* lib = dlopen("libSDL3.so.0", RTLD_NOW | RTLD_NOLOAD))
      f = dlsym(lib, name);
  return f;
#endif
}

// the system's narrow encoding (the program's paths) and UTF-8 (SDL's)
std::string Utf8Of(const char* text)
{
#if defined(_WIN32)
  wchar_t w[1100];
  char u[3300];
  if (!MultiByteToWideChar(CP_ACP, 0, text, -1, w, 1100) || !WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, nullptr, nullptr))
    return {};
  return u;
#else
  return text;
#endif
}
bool NarrowOf(const std::string& utf8, char* out, size_t n)
{
#if defined(_WIN32)
  wchar_t w[1100];
  BOOL lost = FALSE;
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), -1, w, 1100) ||
      !WideCharToMultiByte(CP_ACP, 0, w, -1, out, static_cast<int>(n), nullptr, &lost) || lost)
    return false;
  return true;
#else
  std::snprintf(out, n, "%s", utf8.c_str());
  return utf8.size() < n;
#endif
}

void Answer(void* user, const char* const* files, int)
{
  const unsigned ask = static_cast<unsigned>(reinterpret_cast<uintptr_t>(user));
  std::lock_guard<std::mutex> l(s_lock);
  if (ask != s_ask.load())
    return;   // (an older dialog's answer)
  s_pump = false;
#if !defined(_WIN32)
  if (!files)   // SDL could not show one (no portal, no zenity): kdialog, if the desktop has it
  {
    using GetError = const char* (*)(void);
    const auto err = reinterpret_cast<GetError>(Sdl("SDL_GetError"));
    std::fprintf(stderr, "dialog: SDL has no dialog here (%s)\n", err ? err() : "?");
    Fallback(ask);
    return;
  }
#endif
  if (files && files[0])
    s_chosen = files[0], s_state = 2;
  else
    s_state = 3;   // cancelled (an empty list) or failed (NULL)
}

// What each kind asks (app_dialog_open): the dialog's type (0 a file to open, 1 a place to save, 2 a folder: SDL's
// SDL_FileDialogType), its title ("" the system's own), its filters and the game's folder it opens in (app_paths.h's
// kind, made when missing; -1 none: the caller's start). Create's titles and filters are the launcher 0.6.5's own
// pickers' (Views/ModsView.axaml.cs, FolderPicker.cs, StatPackPicker.cs): the same titles, the same one filter each.
// Where a picker opens is the owner's (2026-11-20): always the game's own folder for its kind, never the Desktop or
// the system's last place.
struct Kind
{
  int type;
  const char* title;
  const Filter* filters;
  int nfilters;
  int place;
};
const Filter k_disc[] = {{"Game disc (ISO, GCM)", "iso;gcm"}, {"Any file", "*"}};
const Filter k_emblem[] = {{"Pictures (PNG, JPG)", "png;jpg;jpeg"}, {"F-Zero GX emblem or garage files (.gci)", "gci"}};
const Filter k_save[] = {{"F-Zero GX save (.gci)", "gci"}, {"Any file", "*"}};
const Filter k_mod[] = {{"Mods", "zip;7z"}};
const Filter k_pack[] = {{"Stat packs", "fzstats"}};
const Filter k_ghost[] = {{"F-Zero GX ghost (.gci)", "gci"}};
Kind KindOf(int kind)
{
  switch (kind)
  {
  case 1: return {2, "", nullptr, 0, -1};   // (Options' STORAGE: the caller's start, the folder the kind has now)
  case 2: return {0, "", k_emblem, 2, APP_PATH_EMBLEMS};
  case 3: return {0, "", k_save, 2, APP_PATH_SAVES};
  case 4: return {0, "Import a mod", k_mod, 1, APP_PATH_MODS};
  case 5: return {0, "Choose a stat pack", k_pack, 1, APP_PATH_BALANCE};
  case 6: return {1, "", k_ghost, 1, APP_PATH_GHOSTS};
  case 7: return {2, "Import a mod's folder", nullptr, 0, APP_PATH_MODS};
  default: return {0, "", k_disc, 2, APP_PATH_DISC};   // (the disc: the caller's start, the folder of the disc it has now; else Disc)
  }
}
// The folder a kind opens in (the system's encoding): the caller's start, else the kind's game folder (made first when
// `make`); "" none (a run with no folders, or one that cannot be made)
std::string StartOf(int folder, const char* start, bool make)
{
  if (start && *start)
    return start;
  const int place = KindOf(folder).place;
  if (place < 0)
    return {};
  const char* dir = make ? app_path_make(place) : app_path(place);
  return dir ? dir : "";
}

#if !defined(_WIN32)
// The program on PATH named `name`, or "" (never installed: the desktop's own)
std::string OnPath(const char* name)
{
  const char* path = std::getenv("PATH");
  std::string all = path && *path ? path : "/usr/local/bin:/usr/bin:/bin";
  for (size_t at = 0; at <= all.size();)
  {
    const size_t end = all.find(':', at);
    const std::string dir = all.substr(at, end == std::string::npos ? std::string::npos : end - at);
    if (!dir.empty())
    {
      const std::string p = dir + "/" + name;
      if (access(p.c_str(), X_OK) == 0)
        return p;
    }
    if (end == std::string::npos)
      break;
    at = end + 1;
  }
  return {};
}
int s_fallback_kind = 0;
std::string s_fallback_at;
// kdialog (KDE's): its answer the path on its output, exit 0; 1 cancelled
void Fallback(unsigned ask)
{
  const std::string tool = OnPath("kdialog");
  if (tool.empty())
  {
    std::fprintf(stderr, "dialog: no kdialog on PATH either: no dialog\n");
    s_state = 3;
    return;
  }
  const Kind k = KindOf(s_fallback_kind);
  std::string filter;
  for (int i = 0; i < k.nfilters; ++i)
  {
    std::string pats;
    for (const char* p = k.filters[i].pattern; *p;)
    {
      const char* end = std::strchr(p, ';');
      const std::string one(p, end ? static_cast<size_t>(end - p) : std::strlen(p));
      pats += (pats.empty() ? "" : " ") + (one == "*" ? std::string("*") : "*." + one);
      p = end ? end + 1 : p + one.size();
    }
    filter += (i ? "\n" : "") + pats + "|" + k.filters[i].name;
  }
  std::vector<std::string> args = {tool};
  if (k.title[0])
    args.push_back("--title"), args.push_back(k.title);
  args.push_back(k.type == 2 ? "--getexistingdirectory" : k.type == 1 ? "--getsavefilename" : "--getopenfilename");
  args.push_back(s_fallback_at.empty() ? std::string(".") : s_fallback_at);
  if (k.type != 2 && !filter.empty())
    args.push_back(filter);
  std::fprintf(stderr, "dialog: asked of %s\n", tool.c_str());
  std::thread([args, ask]() {
    int out[2];
    std::string got;
    int status = -1;
    if (pipe(out) == 0)
    {
      std::vector<char*> argv;
      for (const std::string& a : args)
        argv.push_back(const_cast<char*>(a.c_str()));
      argv.push_back(nullptr);
      posix_spawn_file_actions_t fa;
      posix_spawn_file_actions_init(&fa);
      posix_spawn_file_actions_adddup2(&fa, out[1], 1);
      posix_spawn_file_actions_addclose(&fa, out[0]);
      pid_t pid = 0;
      const int e = posix_spawn(&pid, argv[0], &fa, nullptr, argv.data(), environ);
      posix_spawn_file_actions_destroy(&fa);
      close(out[1]);
      if (e == 0)
      {
        char b[512];
        ssize_t n;
        while ((n = read(out[0], b, sizeof b)) > 0 && got.size() < 8192)
          got.append(b, static_cast<size_t>(n));
        waitpid(pid, &status, 0);
      }
      close(out[0]);
    }
    while (!got.empty() && (got.back() == '\n' || got.back() == '\r'))
      got.pop_back();
    std::lock_guard<std::mutex> l(s_lock);
    if (ask != s_ask.load())
      return;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !got.empty())
      s_chosen = got, s_state = 2;
    else
      s_state = 3;
  }).detach();
}
#endif

// one ask, made where SDL wants it (above)
using PropsCreate = uint32_t (*)(void);
using PropsDestroy = void (*)(uint32_t);
using PropsPointer = bool (*)(uint32_t, const char*, void*);
using PropsNumber = bool (*)(uint32_t, const char*, int64_t);
using PropsString = bool (*)(uint32_t, const char*, const char*);
using PropsBool = bool (*)(uint32_t, const char*, bool);
using DialogWithProps = void (*)(int type, Callback, void* user, uint32_t props);
struct Ask
{
  int folder;
  std::string at;
  void* user;
  FolderDialog folder_dialog;
  FileDialog file_dialog;
  SaveDialog save_dialog;
  DialogWithProps with_props;
};
void Show(const Ask& a)
{
  const Kind k = KindOf(a.folder);
  const char* at = a.at.empty() ? nullptr : a.at.c_str();
  // SDL's dialog with its properties (SDL 3.2 on): the only one that takes a title
  if (a.with_props)
  {
    const auto create = reinterpret_cast<PropsCreate>(Sdl("SDL_CreateProperties"));
    const auto destroy = reinterpret_cast<PropsDestroy>(Sdl("SDL_DestroyProperties"));
    const auto pointer = reinterpret_cast<PropsPointer>(Sdl("SDL_SetPointerProperty"));
    const auto number = reinterpret_cast<PropsNumber>(Sdl("SDL_SetNumberProperty"));
    const auto string = reinterpret_cast<PropsString>(Sdl("SDL_SetStringProperty"));
    const auto boolean = reinterpret_cast<PropsBool>(Sdl("SDL_SetBooleanProperty"));
    const uint32_t props = create && destroy && pointer && number && string && boolean ? create() : 0;
    if (props)
    {
      if (k.nfilters)
      {
        pointer(props, "SDL.filedialog.filters", const_cast<Filter*>(k.filters));   // (static: valid until the answer)
        number(props, "SDL.filedialog.nfilters", k.nfilters);
      }
      if (at)
        string(props, "SDL.filedialog.location", at);
      if (k.title[0])
        string(props, "SDL.filedialog.title", k.title);
      boolean(props, "SDL.filedialog.many", false);
      a.with_props(k.type, Answer, a.user, props);
      destroy(props);   // (SDL has copied what it keeps, as its own SDL_ShowOpenFileDialog does)
      return;
    }
  }
  if (k.type == 1)
    a.save_dialog(Answer, a.user, nullptr, k.filters, k.nfilters, at);
  else if (k.type == 2)
    a.folder_dialog(Answer, a.user, nullptr, at, false);
  else
    a.file_dialog(Answer, a.user, nullptr, k.filters, k.nfilters, at, false);
}
#if !defined(_WIN32)
using MainThreadCallback = void (*)(void* user);
void ShowOnMain(void* p)
{
  Ask* a = static_cast<Ask*>(p);
  Show(*a);
  delete a;
}
#endif
}  // namespace

extern "C" DIALOG_ABI int app_dialog_describe(int folder, const char* start, char* out, size_t n);

// Opens the dialog: folder 1 a folder, 0 a disc image file (ISO, GCM), 2 a picture or a game save file for the
// Garage's emblem imports (PNG, JPG, .gci), 3 the game's save file (.gci: Options' GAME page, Import save), 4 a mod
// (.zip, .7z: Create's Mods), 5 a stat pack file (.fzstats: Create's Balance), 6 a place to save a ghost (.gci: Time
// Attack's EXPORT GHOST, SDL_ShowSaveFileDialog; start the file's offered place and name), 7 a mod's folder (Create's
// Mods, "Folder..."); start the folder (6: the file) it opens at (the system's encoding), NULL the kind's game folder
// (KindOf: Disc, Mods, Balance, Emblems, Import, Ghosts; made when missing). 0 asked,
// -1 SDL has no dialog (the line says so)
extern "C" DIALOG_ABI int app_dialog_open(int folder, const char* start)
{
  Ask a;
  a.folder = folder;
  const std::string at = StartOf(folder, start, true);
  a.at = at.empty() ? std::string() : Utf8Of(at.c_str());
  a.folder_dialog = reinterpret_cast<FolderDialog>(Sdl("SDL_ShowOpenFolderDialog"));
  a.file_dialog = reinterpret_cast<FileDialog>(Sdl("SDL_ShowOpenFileDialog"));
  a.save_dialog = reinterpret_cast<SaveDialog>(Sdl("SDL_ShowSaveFileDialog"));
  a.with_props = reinterpret_cast<DialogWithProps>(Sdl("SDL_ShowFileDialogWithProperties"));
  const int type = KindOf(folder).type;
  if (!a.with_props && (type == 2 ? !a.folder_dialog : type == 1 ? !a.save_dialog : !a.file_dialog))
    return -1;
  const unsigned ask = s_ask.fetch_add(1) + 1;
  {
    std::lock_guard<std::mutex> l(s_lock);
    s_state = 1, s_chosen.clear();
#if !defined(_WIN32)
    s_fallback_kind = folder, s_fallback_at = a.at;
#endif
  }
  a.user = reinterpret_cast<void*>(static_cast<uintptr_t>(ask));
#if defined(_WIN32)
  Show(a);   // (any thread: SDL starts the dialog's own)
#else
  // SDL's main thread (Aurora's, once SDL's video is up): the call handed there, not waited for
  using IsMain = bool (*)(void);
  using RunOnMain = bool (*)(MainThreadCallback, void*, bool);
  using WasInit = uint32_t (*)(uint32_t);
  const auto is_main = reinterpret_cast<IsMain>(Sdl("SDL_IsMainThread"));
  const auto run_on_main = reinterpret_cast<RunOnMain>(Sdl("SDL_RunOnMainThread"));
  const auto was_init = reinterpret_cast<WasInit>(Sdl("SDL_WasInit"));
  const uint32_t video = 0x20u, events = 0x4000u;   // SDL_INIT_VIDEO, SDL_INIT_EVENTS
  using InitSubSystem = bool (*)(uint32_t);
  const auto init = reinterpret_cast<InitSubSystem>(Sdl("SDL_InitSubSystem"));
  const bool video_up = was_init && (was_init(video) & video);
  if (!video_up && is_main && run_on_main && was_init && init && is_main())
  {
    // before Aurora (the disc screen): this thread is SDL's (its events started here, else now), and SDL's pump is ours
    if (!(was_init(events) & events) && !init(events))
    {
      std::lock_guard<std::mutex> l(s_lock);
      s_state = 0;
      std::fprintf(stderr, "dialog: SDL's events do not start: no dialog\n");
      return -1;
    }
    s_pump = true;
    Show(a);
  }
  else if (!is_main || !run_on_main || !was_init || !video_up)
  {
    std::lock_guard<std::mutex> l(s_lock);
    s_state = 0;
    std::fprintf(stderr, "dialog: no file dialog yet (SDL's video is not up: its main thread is not known)\n");
    return -1;
  }
  else if (is_main())
    Show(a);
  else if (!run_on_main(ShowOnMain, new Ask(a), false))
  {
    std::lock_guard<std::mutex> l(s_lock);
    s_state = 0;
    std::fprintf(stderr, "dialog: SDL_RunOnMainThread refused: no dialog\n");
    return -1;
  }
#endif
  char said[400];
  app_dialog_describe(folder, at.c_str(), said, sizeof said);
  std::fprintf(stderr, "dialog: opened: %s\n", said);
  return 0;
}

// What kind `folder` asks, in a line for the log (a hidden run opens none and says this instead): "the system's file
// dialog "Import a mod", filter Mods (*.zip *.7z), one file, start: none"
extern "C" DIALOG_ABI int app_dialog_describe(int folder, const char* start, char* out, size_t n)
{
  const Kind k = KindOf(folder);
  const std::string at = StartOf(folder, start, false);
  std::string filters;
  for (int i = 0; i < k.nfilters; ++i)
  {
    std::string pats;
    for (const char* p = k.filters[i].pattern; *p;)
    {
      const char* end = std::strchr(p, ';');
      const std::string one(p, end ? static_cast<size_t>(end - p) : std::strlen(p));
      pats += (pats.empty() ? "" : " ") + (one == "*" ? std::string("*") : "*." + one);
      p = end ? end + 1 : p + one.size();
    }
    filters += (i ? ", " : "") + std::string(k.filters[i].name) + " (" + pats + ")";
  }
  std::snprintf(out, n, "the system's %s dialog %s%s%s, filter%s %s, %s, start: %s", k.type == 2 ? "folder" : k.type == 1 ? "save" : "file",
                k.title[0] ? "\"" : "", k.title[0] ? k.title : "(no title)", k.title[0] ? "\"" : "", k.nfilters == 1 ? "" : "s",
                k.nfilters ? filters.c_str() : "none", k.type == 2 ? "one folder" : k.type == 1 ? "one place" : "one file",
                at.empty() ? "none" : at.c_str());
  return 0;
}

// The dialog's answer once: 1 and the path chosen (the system's encoding), -1 closed with nothing (or a path the
// system's encoding cannot hold), 0 none yet (or no dialog)
extern "C" DIALOG_ABI int app_dialog_take(char* out, size_t n)
{
  std::lock_guard<std::mutex> l(s_lock);
  if (s_state == 2)
  {
    s_state = 0;
    return NarrowOf(s_chosen, out, n) ? 1 : -1;
  }
  if (s_state == 3)
    return s_state = 0, -1;
  return 0;
}

// Linux before Aurora: SDL's pump while a dialog asked on this thread is open (the portal's answer); nothing otherwise
extern "C" DIALOG_ABI void app_dialog_pump(void)
{
#if !defined(_WIN32)
  if (!s_pump)
    return;
  using Pump = void (*)(void);
  static const auto pump = reinterpret_cast<Pump>(Sdl("SDL_PumpEvents"));
  if (pump)
    pump();
#endif
}

extern "C" DIALOG_ABI int app_dialog_open_now(void)
{
  std::lock_guard<std::mutex> l(s_lock);
  return s_state == 1;
}
