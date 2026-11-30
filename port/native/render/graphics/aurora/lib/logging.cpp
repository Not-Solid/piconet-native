#include "logging.hpp"

#include <cstdio>

namespace aurora {
namespace {
LogSink g_logSink = nullptr;
}  // namespace
LogLevel g_logLeast = LogLevel::Debug;

void set_log(LogSink sink, LogLevel least) noexcept { g_logSink = sink, g_logLeast = least; }

const char* log_level_name(LogLevel level) noexcept {
  switch (level) {
  case LogLevel::Debug: return "debug";
  case LogLevel::Info: return "info";
  case LogLevel::Warning: return "warning";
  case LogLevel::Error: return "error";
  case LogLevel::Fatal: return "fatal";
  }
  return "unknown";
}

void log_internal(const LogLevel level, const char* module, const char* message, const unsigned int len) noexcept {
  if (module == nullptr)
    module = "";
  if (g_logSink == nullptr)
    std::fprintf(stderr, "[%s] [%s] %.*s\n", log_level_name(level), module, static_cast<int>(len), message);
  else
    g_logSink(level, module, message, len);
}
} // namespace aurora
