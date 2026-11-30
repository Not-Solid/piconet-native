#pragma once
// The renderer's log lines by module (Log.debug / info / warn / error / fatal; render1-vk43's level + sink, render1-vk49's own
// Module). Where they go is the present module's (set_log: its sink and the least level written); a fatal line's sink never
// returns there (aurora_present.cpp on_fatal: the renderer stops for the run, never the process); with no sink a fatal line aborts.

#include <fmt/base.h>
#include <fmt/format.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace aurora {
enum class LogLevel { Debug, Info, Warning, Error, Fatal };
using LogSink = void (*)(LogLevel level, const char* module, const char* message, unsigned int len);
void set_log(LogSink sink, LogLevel least) noexcept;
const char* log_level_name(LogLevel level) noexcept;
void log_internal(LogLevel level, const char* module, const char* message, unsigned int len) noexcept;
extern LogLevel g_logLeast;

// One module's lines: `static Module Log("aurora::gfx");` then `Log.info("{} made", n);` (fmt's format, checked when compiled)
struct Module {
  const char* name;
  explicit constexpr Module(const char* name) noexcept : name(name) {}

  template <typename... T>
  void line(LogLevel level, fmt::format_string<T...> text, T&&... args) const noexcept {
    if (level < g_logLeast)
      return;
    const std::string s = fmt::format(text, std::forward<T>(args)...);
    log_internal(level, name, s.data(), static_cast<unsigned int>(s.size()));
  }
  template <typename... T>
  void debug(fmt::format_string<T...> text, T&&... args) const noexcept { line(LogLevel::Debug, text, std::forward<T>(args)...); }
  template <typename... T>
  void info(fmt::format_string<T...> text, T&&... args) const noexcept { line(LogLevel::Info, text, std::forward<T>(args)...); }
  template <typename... T>
  void warn(fmt::format_string<T...> text, T&&... args) const noexcept { line(LogLevel::Warning, text, std::forward<T>(args)...); }
  template <typename... T>
  void error(fmt::format_string<T...> text, T&&... args) const noexcept { line(LogLevel::Error, text, std::forward<T>(args)...); }
  template <typename... T>
  [[noreturn]] void fatal(fmt::format_string<T...> text, T&&... args) const noexcept {
    line(LogLevel::Fatal, text, std::forward<T>(args)...);
    std::abort();
  }
};
} // namespace aurora
