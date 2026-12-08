// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C++ checks (lobby_checks.cpp) against Launcher.Core's ServerMessages.Checked, over what the C# kept of the
// protocol's server vectors and of make_checks.py's messages (vectors/checks.tsv.xz, written by record/: Record
// checks): each input checked here and written again must be the C#'s bytes ("=": the input itself; "!": nothing
// kept; "~": kept, not writable). The one difference allowed and
// counted is the codec's (protocol/cxx/json_wire.h): a null item of a list, which C# keeps and C++ drops.
//   test_checks VECTORS
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "lobby_checks.h"

namespace lobby = fzgx::net::lobby;
namespace jw = fzgx::json_wire;

namespace
{
std::vector<std::string> Split(const std::string& line)
{
  std::vector<std::string> f;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t tab = line.find('\t', at);
    f.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
    if (tab == std::string::npos)
      return f;
    at = tab + 1;
  }
}

void Canon(const jw::Value& v, jw::Out& o)
{
  switch (v.kind)
  {
  case jw::Value::Kind::Null: o.text += "null"; break;
  case jw::Value::Kind::True: o.text += "true"; break;
  case jw::Value::Kind::False: o.text += "false"; break;
  case jw::Value::Kind::Number: o.text += v.text; break;
  case jw::Value::Kind::String: jw::PutString(o, v.text); break;
  case jw::Value::Kind::Array:
  {
    o.text += '[';
    bool first = true;
    for (const auto& item : v.items)
      if (item.kind != jw::Value::Kind::Null)
      {
        if (!first)
          o.text += ',';
        first = false;
        Canon(item, o);
      }
    o.text += ']';
    break;
  }
  case jw::Value::Kind::Object:
  {
    o.text += '{';
    bool first = true;
    for (const auto& [k, item] : v.members)
    {
      jw::Key(o, first, k);
      Canon(item, o);
    }
    o.text += '}';
    break;
  }
  }
}

std::string WithoutNullItems(const std::string& text)
{
  jw::Value v;
  if (!jw::Parse(text, v))
    return "(no JSON)";
  jw::Out o;
  Canon(v, o);
  return o.text;
}
}  // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::cerr << "usage: test_checks VECTORS\n";
    return 2;
  }
  std::ifstream in(argv[1], std::ios::binary);
  if (!in)
  {
    std::cerr << "checks: cannot read " << argv[1] << "\n";
    return 1;
  }
  int lines = 0, exact = 0, dropped = 0, holes = 0, failures = 0;
  std::string line;
  while (std::getline(in, line))
  {
    if (line.empty() || line[0] == '#')
      continue;
    const auto f = Split(line);
    if (f.size() != 3)
    {
      std::cerr << "checks: not three columns: " << line << "\n";
      ++failures;
      continue;
    }
    ++lines;
    const auto m = fzgx::net::CheckedMessage(f[1]);
    std::string got = m ? lobby::Encode(*m) : "!";
    if (got.empty())
      got = "~";
    const std::string& want = f[2] == "=" ? f[1] : f[2];
    if (got == want)
      ++exact, dropped += got == "!";
    else if (got.size() > 1 && want.size() > 1 && WithoutNullItems(got) == WithoutNullItems(want))
      ++holes;
    else if (++failures <= 12)
      std::cerr << "checks: " << f[0] << "\n  input    " << f[1].substr(0, 1500) << "\n  C++      " << got.substr(0, 1500)
                << "\n  C#       " << want.substr(0, 1500) << "\n";
  }
  std::cout << "checks (C++): " << lines << " server lines, " << exact << " byte for byte (" << dropped
            << " dropped as C# drops them), " << holes << " with a list's null item dropped, " << failures << " differences\n";
  return failures == 0 && lines > 0 ? 0 : 1;
}
