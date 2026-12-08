// net_feed.cpp: a Velopack feed's files fetched (net_feed.h says what and why).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "net_feed.h"

#include <curl/curl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
constexpr std::size_t kFeedMost = 4u << 20;   // a feed file bigger than this is no feed

void Why(char* why, std::size_t n, const std::string& text)
{
  if (why && n)
    std::snprintf(why, n, "%s", text.c_str());
}

bool IsUrl(const char* feed) { return std::strncmp(feed, "http://", 7) == 0 || std::strncmp(feed, "https://", 8) == 0; }

std::string Join(const char* feed, const char* name)
{
  std::string s = feed;
  while (!s.empty() && (s.back() == '/' || s.back() == '\\'))
    s.pop_back();
#if defined(_WIN32)
  const char sep = IsUrl(feed) ? '/' : '\\';
#else
  const char sep = '/';
#endif
  return s + sep + name;
}

// a file's name as a feed may give it (net_feed.h)
bool PlainName(const std::string& s, const std::string& ending)
{
  if (s.size() <= ending.size() || s.size() > 200 || s.compare(s.size() - ending.size(), ending.size(), ending) != 0 || s[0] == '.')
    return false;
  for (char c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'))
      return false;
  return s.find("..") == std::string::npos;
}

// ---- curl
void GlobalInit()
{
  static bool done = false;   // (this unit's calls come from one thread: app_update.c's)
  if (!done)
    curl_global_init(CURL_GLOBAL_DEFAULT), done = true;
}

void Common(CURL* c, const std::string& url, const char* agent, char* error)
{
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);   // (GitHub's download link answers with its file servers' address)
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 20000L);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 256L);   // a transfer stalled for a minute is given up
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
  curl_easy_setopt(c, CURLOPT_USERAGENT, agent && *agent ? agent : "Piconet");
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, error);
  curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));   // (net_thread.cpp's)
}

std::string CurlWhy(CURLcode r, const char* error)
{
  return error[0] ? std::string(error) : std::string(curl_easy_strerror(r));
}

size_t ToText(char* p, size_t size, size_t count, void* user)
{
  auto* s = static_cast<std::string*>(user);
  const size_t n = size * count;
  if (s->size() + n > kFeedMost)
    return 0;   // (too big: the transfer fails)
  s->append(p, n);
  return n;
}

bool ReadText(const char* feed, const char* name, const char* agent, std::string& out, char* why, std::size_t n)
{
  out.clear();
  const std::string where = Join(feed, name);
  if (!IsUrl(feed))
  {
    FILE* f = std::fopen(where.c_str(), "rb");
    if (!f)
      return Why(why, n, "no " + where), false;
    char buf[65536];
    size_t k;
    while ((k = std::fread(buf, 1, sizeof buf, f)) > 0 && out.size() + k <= kFeedMost)
      out.append(buf, k);
    std::fclose(f);
    return true;
  }
  GlobalInit();
  CURL* c = curl_easy_init();
  if (!c)
    return Why(why, n, "curl_easy_init failed"), false;
  char error[CURL_ERROR_SIZE] = {0};
  Common(c, where, agent, error);
  curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 120000L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, &ToText);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
  const CURLcode r = curl_easy_perform(c);
  curl_easy_cleanup(c);
  if (r != CURLE_OK)
    return Why(why, n, where + ": " + CurlWhy(r, error)), false;
  return true;
}

struct Fetch
{
  FILE* f = nullptr;
  const int* hold = nullptr;
  uint64_t* have = nullptr;   // (net_feed.h: the file's size as it grows)
  uint64_t size = 0;
};
void Have(Fetch& t, uint64_t size)
{
  t.size = size;
  if (t.have)
    __atomic_store_n(t.have, size, __ATOMIC_RELEASE);
}
size_t ToFile(char* p, size_t size, size_t count, void* user)
{
  auto* t = static_cast<Fetch*>(user);
  const size_t k = std::fwrite(p, size, count, t->f) * size;
  Have(*t, t->size + k);
  return k;
}
int Progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
  const int* hold = static_cast<Fetch*>(user)->hold;
  return hold && __atomic_load_n(hold, __ATOMIC_ACQUIRE) ? 1 : 0;
}
long long SizeOf(FILE* f)
{
  if (std::fseek(f, 0, SEEK_END) != 0)
    return -1;
#if defined(_WIN32)
  return _ftelli64(f);
#else
  return ftello(f);
#endif
}
}  // namespace

extern "C" int net_feed_plain_name(const char* name, const char* ending)
{
  return name && ending && PlainName(name, ending) ? 1 : 0;
}

extern "C" int net_feed_text(const char* feed, const char* name, const char* agent, char** out, char* why, size_t n)
{
  *out = nullptr;
  std::string text;
  if (!ReadText(feed, name, agent, text, why, n))
    return -1;
  char* p = static_cast<char*>(std::malloc(text.size() + 1));
  if (!p)
    return Why(why, n, "out of memory"), -1;
  std::memcpy(p, text.data(), text.size());
  p[text.size()] = 0;
  *out = p;
  return 0;
}

extern "C" int net_feed_fetch(const char* feed, const char* file, const char* path, const char* agent, const int* hold,
                              uint64_t* have, char* why, size_t n)
{
  const std::string where = Join(feed, file);
  FILE* f = std::fopen(path, "ab");
  if (!f)
    return Why(why, n, std::string("cannot write ") + path), -1;
  long long from = SizeOf(f);
  if (from < 0)
    return std::fclose(f), Why(why, n, std::string("cannot read the size of ") + path), -1;
  Fetch fetch{f, hold, have};
  Have(fetch, static_cast<uint64_t>(from));
  if (!IsUrl(feed))
  {
    // a folder's feed (tests): copied in parts, the hold seen between them
    FILE* in = std::fopen(where.c_str(), "rb");
    if (!in)
      return std::fclose(f), Why(why, n, "no " + where), -1;
#if defined(_WIN32)
    const bool seek = _fseeki64(in, from, SEEK_SET) == 0;
#else
    const bool seek = fseeko(in, from, SEEK_SET) == 0;
#endif
    static char buf[1 << 20];
    size_t k = 0;
    int held = 0;
    while (seek && !(held = hold && __atomic_load_n(hold, __ATOMIC_ACQUIRE)) && (k = std::fread(buf, 1, sizeof buf, in)) > 0)
    {
      if (std::fwrite(buf, 1, k, f) != k)
        break;
      Have(fetch, fetch.size + k);
    }
    const bool read_err = std::ferror(in) || !seek;
    std::fclose(in);
    if (std::fclose(f) != 0 || read_err)
      return Why(why, n, "the copy of " + where + " failed"), -1;
    return held ? 1 : 0;
  }
  GlobalInit();
  for (int round = 0; round < 2; round++)
  {
    CURL* c = curl_easy_init();
    if (!c)
      return std::fclose(f), Why(why, n, "curl_easy_init failed"), -1;
    char error[CURL_ERROR_SIZE] = {0};
    Common(c, where, agent, error);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, &ToFile);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &fetch);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, &Progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &fetch);
    if (from > 0)
      curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(from));
    const CURLcode r = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    if (r == CURLE_OK)
      return std::fclose(f) == 0 ? 0 : (Why(why, n, std::string("cannot write ") + path), -1);
    if (r == CURLE_ABORTED_BY_CALLBACK)
      return std::fclose(f), 1;
    // a server that cannot resume (no ranges: it answers with the whole file, which curl refuses as a range error):
    // from nothing, once. (A part as long as the file or longer is answered 416, which curl takes as a finished
    // resume: the caller, who knows the size, sees it.)
    if (from > 0 && round == 0 && (r == CURLE_RANGE_ERROR || code == 416))
    {
      std::fclose(f);
      if (!(f = std::fopen(path, "wb")))
        return Why(why, n, std::string("cannot write ") + path), -1;
      from = 0;
      fetch.f = f;
      Have(fetch, 0);
      continue;
    }
    std::fclose(f);
    return Why(why, n, where + ": " + CurlWhy(r, error)), -1;
  }
  std::fclose(f);
  return Why(why, n, where + ": not fetched"), -1;
}
