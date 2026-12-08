/* emblem_files.h: the emblems' files of the lobby link (net/README.md "Emblems: hide, report, the disk cache"), on a
 * worker thread of their own so no frame waits on a disk:
 *   the disk cache   other players' pictures by name (the SHA-256 of their 8192 bytes, as the link names them) in
 *                    ONE file, CACHE/emblems/emblems.slots (app_paths.h APP_PATH_CACHE: under PICONET_LOCALAPPDATA /
 *                    %LOCALAPPDATA% on a player's start; a run with no folders has no cache): kMostFiles fixed slots of
 *                    8 KiB behind a table (a slot's name, its last use, valid). A picture is taken only when its bytes
 *                    hash to its name (else its slot is let go and the picture asked of the server again: a damaged
 *                    slot never spreads). A new picture takes a free slot, else the one used longest ago (a read
 *                    touches its use); its bytes are written first, then its table entry (a crash leaves at worst
 *                    one slot unusable). The one-file-a-picture cache before it (CACHE/emblems/<name>.rgb5a3) is
 *                    taken in at the worker's start, each file checked by its hash, and the files taken removed.
 *   the hide list    the players whose emblems this player hides (Social's HIDE EMBLEMS, and REPORT), by their tag
 *                    (the server's, from the player's key: the same player has the same tag at every visit to one
 *                    server), with the name they had: PROGRAM/hidden-emblems.txt, one "TAG NAME" a line. Read once when
 *                    the link starts, written after each change (on the worker).
 * Host memory only; nothing here touches the game. Used by net_lobby.cpp on the frame thread.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NET_EMBLEM_FILES_H
#define NET_EMBLEM_FILES_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fzgx::net
{
using EmblemBytes = std::array<std::uint8_t, 8192>;

class EmblemFiles
{
public:
  static constexpr std::size_t kMostFiles = 1024;   // the cache file's slots: 8 MiB of pictures
  static constexpr std::size_t kMostHidden = 500;
  using Hash = std::function<std::string(const std::uint8_t*, std::size_t)>;   // SHA-256 as lowercase hex

  // cache_dir: the cache's folder ("" none: no disk cache); hide_file: the hide list's file ("" none: kept in memory)
  EmblemFiles(std::string cache_dir, std::string hide_file, Hash hash);
  ~EmblemFiles();
  EmblemFiles(const EmblemFiles&) = delete;
  EmblemFiles& operator=(const EmblemFiles&) = delete;

  bool CacheOn() const { return !cacheDir_.empty(); }
  void Want(const std::string& name);                       // a read asked; its answer comes by Take
  void Put(const std::string& name, const EmblemBytes& pic);   // kept (a file already there is left as it is)
  struct Got
  {
    std::string name;
    bool found = false;
    EmblemBytes pic{};
  };
  std::vector<Got> Take();                                  // the reads done since the last Take
  std::vector<std::string> TakeSaid();                      // the worker's log lines since the last take

  // the hide list (the frame thread's copy; each change saved on the worker)
  bool Hidden(const std::string& tag) const;
  void Hide(const std::string& tag, const std::string& name, bool hide);
  std::size_t HiddenCount() const { return hidden_.size(); }

private:
  struct Job;
  void Run();
  void Post(Job job);
  std::string cacheDir_, hideFile_;
  Hash hash_;
  std::vector<std::pair<std::string, std::string>> hidden_;   // tag, name
  struct Worker;
  Worker* w_;
};
}  // namespace fzgx::net
#endif
