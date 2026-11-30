// mods/mods.h: the mod library, a C++20 port of the 0.6.5 launcher's (Launcher.Core ModOverlay.cs, Files/ModArchive.cs,
// ModGuard.cs, ModImport.cs, ModLibrary.cs, ModTree.cs): the same Mods folder, manifests, ids, names, defaults,
// verdicts and refusal words. README.md beside include/ has the map. A host unit (Windows' convention); it calls no
// program function.
//
//   mods::ModLibrary lib(mods_folder);                       // app_path(APP_PATH_MODS)
//   auto list = lib.Read();                                  // the cards, top first
//   auto s = mods::ModImport::Survey(archive, mods::DiscFiles(disc));   // the chooser (s.survey->Tree())
//   auto r = mods::ModImport::Import(*s.survey, s.survey->OnByDefault(), disc, lib.Folder(), progress, cancelled);
//   list.push_back({*r.mod, folder, true}); lib.Save(list);  // order, switches, ticks (manifest.WithOn(ticks))
//   lib.Remove(mod);
//   auto overlay = mods::ModOverlay::Of(lib.Read());         // overlay.offline / overlay.guarded for mod_files
//
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mods/archive.h"
#include "mods/guard.h"
#include "mods/import.h"
#include "mods/library.h"
#include "mods/overlay.h"
#include "mods/tree.h"
