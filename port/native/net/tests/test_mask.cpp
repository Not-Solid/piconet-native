// test_mask.cpp: chat_mask.cpp held to Launcher.Core's ChatMask.Of (vectors/masks.tsv.xz, recorded by tests/record
// from make_masks.py's texts) and to the launcher's own test cases (ChatMaskTests.TheMaskCoversTheWordsAsWritten).
//   test_mask VECTORS.tsv
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <cstdio>
#include <fstream>
#include <string>

#include "chat_mask.h"

namespace
{
std::string Unhex(const std::string& h)
{
  std::string out;
  for (std::size_t i = 0; i + 1 < h.size(); i += 2)
    out += static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16));
  return out;
}
}   // namespace

int main(int argc, char** argv)
{
  using fzgx::net::chat::Masked;
  int bad = 0, n = 0;
  // the launcher's own cases
  const char* cases[][2] = {{"what the fuck", "what the ****"},
                            {"F U C K this", "* * * * this"},
                            {"you sp1c", "you ****"},
                            {"sh!tty boost", "****** boost"},
                            {"nice cockpit, great class", "nice cockpit, great class"},
                            {"Scunthorpe hell damn", "Scunthorpe hell damn"},
                            {"\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF",
                             "\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF"}};
  for (const auto& c : cases)
    if (Masked(c[0]) != c[1])
      std::printf("case \"%s\": \"%s\", the launcher's \"%s\"\n", c[0], Masked(c[0]).c_str(), c[1]), bad++;
  if (argc < 2)
    return bad ? 1 : 0;
  std::ifstream in(argv[1]);
  std::string line;
  while (std::getline(in, line))
  {
    if (line.empty() || line[0] == '#')
      continue;
    const auto tab = line.find('\t');
    const std::string text = Unhex(line.substr(0, tab)), shown = Unhex(line.substr(tab + 1));
    n++;
    const std::string mine = Masked(text);
    if (mine != shown && bad++ < 20)
      std::printf("differs: \"%s\": \"%s\", the launcher's \"%s\"\n", text.c_str(), mine.c_str(), shown.c_str());
  }
  std::printf("mask (C++): %d texts and the launcher's 7 cases, %d differences\n", n, bad);
  return bad ? 1 : 0;
}
