// main.cpp: runs every TEST (or those whose names hold argv[1]); exit 1 on any failure.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "harness.h"
#include "text.h"

std::string test::Sha(const Bytes& b)
{
  return mods::text::Sha256Hex(b.data(), b.size());
}

int main(int argc, char** argv)
{
  int run = 0, skipped = 0, failed_cases = 0;
  for (const auto& c : test::Cases())
  {
    if (argc > 1 && std::string(c.name).find(argv[1]) == std::string::npos)
      continue;
    const int before = test::Failures();
    try
    {
      c.run();
    }
    catch (const test::Skip& s)
    {
      std::printf("skip %s: %s\n", c.name, s.why.c_str());
      ++skipped;
      continue;
    }
    catch (const std::exception& e)
    {
      std::printf("  FAIL %s threw: %s\n", c.name, e.what());
      ++test::Failures();
    }
    ++run;
    if (test::Failures() != before)
    {
      ++failed_cases;
      std::printf("FAIL %s\n", c.name);
    }
    else
      std::printf("ok   %s\n", c.name);
  }
  std::printf("%d run, %d failed, %d skipped\n", run, failed_cases, skipped);
  return failed_cases ? 1 : 0;
}
