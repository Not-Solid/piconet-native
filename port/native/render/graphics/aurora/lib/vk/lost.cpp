// (lost-1) A VULKAN CALL THAT FAILED, ABOVE ALL A LOST DEVICE: lost.hpp says what happens and why.
#include "lost.hpp"

#include "frame.hpp"  // (kInFlight)
#include "addrmap.hpp"  // (amd-6: the fault address's owner)
#include "lifecheck.hpp"  // (amd-6: THE LIFE CHECK's line at a failure)

#include "vk.hpp"  // (vk_try, vk_try_value)
#include "../fzr/batch.hpp"  // (cover_lift_ms)
#include "../gfx/pipeline_cache.hpp"  // (ms_since_process_start)
#include "../logging.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace aurora::vk::lost {
namespace {
constexpr Module Log("aurora::vk");
thread_local const Doing* t_doing = nullptr;
std::atomic<const Dev*> g_dev{nullptr};
std::atomic<uint64_t> g_frameNow{0};
std::atomic<bool> g_failing{false};  // (the first failure is being said)
std::atomic<bool> g_said{false};     // (its words are kept: failure_words)
std::atomic<int> g_lost{0};
char g_words[512];

void thread_words(char* out, size_t n) {
#ifdef _WIN32
  char name[96] = "unnamed";
  PWSTR w = nullptr;
  if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &w)) && w != nullptr) {
    if (w[0] != 0)
      std::snprintf(name, sizeof name, "%ls", w);
    LocalFree(w);
  }
  std::snprintf(out, n, "thread %lu \"%s\"", static_cast<unsigned long>(GetCurrentThreadId()), name);
#else
  char name[32] = "unnamed";
  pthread_getname_np(pthread_self(), name, sizeof name);
  std::snprintf(out, n, "thread %ld \"%s\"", static_cast<long>(syscall(SYS_gettid)), name);
#endif
}

[[noreturn]] void park() {
  for (;;)
    std::this_thread::sleep_for(std::chrono::hours(24));
}

const char* address_type_name(VkDeviceFaultAddressTypeEXT t) {
  switch (t) {
  case VK_DEVICE_FAULT_ADDRESS_TYPE_NONE_EXT: return "none";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT: return "an invalid read";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT: return "an invalid write";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_EXECUTE_INVALID_EXT: return "an invalid execute";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_UNKNOWN_EXT: return "an instruction pointer (fault unknown)";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_INVALID_EXT: return "an instruction pointer (invalid)";
  case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_FAULT_EXT: return "an instruction pointer (fault)";
  default: return "an unknown type";
  }
}

// what the driver tells of the loss (VK_EXT_device_fault): its description, the addresses, the vendor's codes. The vendor's binary
// dump is not asked (its feature is not enabled: it can be large, and our log is text)
void say_device_fault(const Dev* d) {
  if (d == nullptr || d->dev == VK_NULL_HANDLE) {
    std::fprintf(stderr, "[vk] device fault: no device yet\n");
    return;
  }
  if (!d->deviceFault || vkGetDeviceFaultInfoEXT == nullptr) {
    std::fprintf(stderr, "[vk] device fault: VK_EXT_device_fault %s: the driver tells nothing more\n",
                 d->deviceFault ? "enabled but its entry point is missing" : "not offered by this device's driver");
    return;
  }
  VkDeviceFaultCountsEXT counts{VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
  VkResult r = vkGetDeviceFaultInfoEXT(d->dev, &counts, nullptr);
  if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
    std::fprintf(stderr, "[vk] device fault: vkGetDeviceFaultInfoEXT (the counts) returned %d (%s)\n", static_cast<int>(r), result_name(r));
    return;
  }
  counts.vendorBinarySize = 0;  // (not asked: the feature is off)
  std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
  std::vector<VkDeviceFaultVendorInfoEXT> vendors(counts.vendorInfoCount);
  VkDeviceFaultInfoEXT info{VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
  info.pAddressInfos = addresses.empty() ? nullptr : addresses.data();
  info.pVendorInfos = vendors.empty() ? nullptr : vendors.data();
  r = vkGetDeviceFaultInfoEXT(d->dev, &counts, &info);
  if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
    std::fprintf(stderr, "[vk] device fault: vkGetDeviceFaultInfoEXT returned %d (%s)\n", static_cast<int>(r), result_name(r));
    return;
  }
  char description[VK_MAX_DESCRIPTION_SIZE + 1];
  std::memcpy(description, info.description, VK_MAX_DESCRIPTION_SIZE);
  description[VK_MAX_DESCRIPTION_SIZE] = 0;
  std::fprintf(stderr, "[vk] device fault (VK_EXT_device_fault%s): \"%s\"; %u address infos, %u vendor infos\n",
               r == VK_INCOMPLETE ? ", incomplete" : "", description, counts.addressInfoCount, counts.vendorInfoCount);
  for (uint32_t i = 0; i < counts.addressInfoCount && i < 32; ++i) {
    const VkDeviceFaultAddressInfoEXT& a = addresses[i];
    std::fprintf(stderr, "[vk] device fault: address %u: %s at 0x%016llx (precision 0x%llx: 0x%016llx..0x%016llx)\n", i,
                 address_type_name(a.addressType), static_cast<unsigned long long>(a.reportedAddress),
                 static_cast<unsigned long long>(a.addressPrecision),
                 static_cast<unsigned long long>(a.reportedAddress & ~(a.addressPrecision - 1)),
                 static_cast<unsigned long long>((a.reportedAddress & ~(a.addressPrecision - 1)) + a.addressPrecision - 1));
    addrmap::say(a.reportedAddress, a.addressPrecision);  // (amd-6: whose memory it is, where it can be learnt)
  }
  for (uint32_t i = 0; i < counts.vendorInfoCount && i < 32; ++i) {
    const VkDeviceFaultVendorInfoEXT& v = vendors[i];
    char text[VK_MAX_DESCRIPTION_SIZE + 1];
    std::memcpy(text, v.description, VK_MAX_DESCRIPTION_SIZE);
    text[VK_MAX_DESCRIPTION_SIZE] = 0;
    std::fprintf(stderr, "[vk] device fault: vendor %u: \"%s\", code 0x%016llx, data 0x%016llx\n", i, text,
                 static_cast<unsigned long long>(v.vendorFaultCode), static_cast<unsigned long long>(v.vendorFaultData));
  }
}

// THE RECENT PAST (lost.hpp sent / done / freed): small rings, written without a lock (a diagnostic: a torn entry is possible
// only while a failure is said, and every entry is plain numbers and static texts)
constexpr uint32_t kSent = 6, kFreed = 32;
Sent g_sent[kSent];
std::atomic<uint32_t> g_sentN{0};
std::atomic<uint64_t> g_done{0};
struct Freed {
  double ms;
  const char* what;
  uint64_t handle, frame, done;
};
Freed g_freed[kFreed];
std::atomic<uint32_t> g_freedN{0};
double g_sentMs[kSent];

void say_recent() {
  const uint64_t doneNow = g_done.load(std::memory_order_relaxed);
  const uint32_t n = g_sentN.load(std::memory_order_acquire);
  std::fprintf(stderr, "[vk] the frames submitted last (the GPU done up to frame %llu: a frame after it may be the one it faulted on):\n",
               static_cast<unsigned long long>(doneNow));
  for (uint32_t k = n > kSent ? n - kSent : 0; k < n; ++k) {
    const Sent& s = g_sent[k % kSent];
    std::fprintf(stderr, "[vk]   frame %llu (%s) submitted at %.0f ms%s: passes %u, draw commands %u, indirect draws %u (commands %u, "
                 "the most in one %u), pipelines bound for the first time %u, pipelines made in its walk %u, textures made %llu, uploads %llu\n",
                 static_cast<unsigned long long>(s.frame), s.kind, g_sentMs[k % kSent], s.frame > doneNow ? ", NOT known done" : ", done",
                 s.passes, s.draws, s.indirect, s.commands, s.most, s.firstBound, s.made, static_cast<unsigned long long>(s.textures),
                 static_cast<unsigned long long>(s.uploads));
    std::fprintf(stderr, "[vk]     its buffers (amd-6): records %016llx bytes 0..%llu, storage %016llx bytes 0..%llu, GX vertices %016llx "
                 "(this frame's %llu bytes), GX indices %016llx (this frame's %llu bytes), indirect %016llx bytes %llu..%llu\n",
                 static_cast<unsigned long long>(s.records), static_cast<unsigned long long>(s.recordsBytes),
                 static_cast<unsigned long long>(s.storage), static_cast<unsigned long long>(s.storageBytes),
                 static_cast<unsigned long long>(s.vertices), static_cast<unsigned long long>(s.vertexBytes),
                 static_cast<unsigned long long>(s.indices), static_cast<unsigned long long>(s.indexBytes),
                 static_cast<unsigned long long>(s.indirectBuf), static_cast<unsigned long long>(s.indirectAt),
                 static_cast<unsigned long long>(s.indirectAt + s.indirectBytes));
  }
  const uint32_t f = g_freedN.load(std::memory_order_acquire);
  // (the retire queue lets a frame's objects go when that frame's slot is waited, kInFlight walks later: "frame F walked, the GPU done
  // up to F-2" is the usual; an object let go at once, not through the queue, while a frame that used it was not done is the suspect)
  std::fprintf(stderr, "[vk] the last %u images and buffers let go (of %u since the start; the usual: done up to the walked frame - %u):%s\n",
               f < kFreed ? f : kFreed, f, kInFlight, f == 0 ? " none" : "");
  for (uint32_t k = f > kFreed ? f - kFreed : 0; k < f; ++k) {
    const Freed& x = g_freed[k % kFreed];
    std::fprintf(stderr, "[vk]   %s %016llx at %.0f ms, frame %llu walked, the GPU done up to %llu%s\n", x.what,
                 static_cast<unsigned long long>(x.handle), x.ms, static_cast<unsigned long long>(x.frame),
                 static_cast<unsigned long long>(x.done), x.frame > x.done + kInFlight ? " (MORE frames than the usual not known done)" : "");
  }
}

// the call's name alone (VKCHECK's text is the whole call: "vkQueueSubmit2(d.queue, 1, &si, c.fence)")
std::string call_name(const char* call) {
  std::string s = call != nullptr ? call : "a Vulkan call";
  if (const size_t p = s.find('('); p != std::string::npos)
    s.resize(p);
  return s;
}
}  // namespace

Scope::Scope(const Doing& d) noexcept : before_(t_doing) { t_doing = &d; }
Scope::~Scope() noexcept { t_doing = before_; }
const Doing* doing() noexcept { return t_doing; }

void sent(const Sent& s) noexcept {
  const uint32_t k = g_sentN.load(std::memory_order_relaxed);
  g_sent[k % kSent] = s;
  g_sentMs[k % kSent] = gfx::ms_since_process_start();
  g_sentN.store(k + 1, std::memory_order_release);
}
void done(uint64_t frame) noexcept {
  if (frame > g_done.load(std::memory_order_relaxed))
    g_done.store(frame, std::memory_order_relaxed);
}
void freed(const char* what, uint64_t handle) noexcept {
  if (handle == 0)
    return;
  const uint32_t k = g_freedN.fetch_add(1, std::memory_order_acq_rel);
  g_freed[k % kFreed] = {gfx::ms_since_process_start(), what, handle, g_frameNow.load(std::memory_order_relaxed),
                         g_done.load(std::memory_order_relaxed)};
}

void device_made(const Dev& d) noexcept { g_dev.store(&d, std::memory_order_release); }
void frame_now(uint64_t frame) noexcept { g_frameNow.store(frame, std::memory_order_relaxed); }

const char* result_name(VkResult r) noexcept {
  switch (r) {
  case VK_SUCCESS: return "VK_SUCCESS";
  case VK_NOT_READY: return "VK_NOT_READY";
  case VK_TIMEOUT: return "VK_TIMEOUT";
  case VK_INCOMPLETE: return "VK_INCOMPLETE";
  case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
  case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
  case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
  case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
  case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
  case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
  case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
  case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
  case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
  case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
  case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
  case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
  case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
  case VK_ERROR_UNKNOWN: return "VK_ERROR_UNKNOWN";
  case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
  case VK_ERROR_FRAGMENTATION: return "VK_ERROR_FRAGMENTATION";
  case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
  case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
  case VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT: return "VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT";
  case VK_PIPELINE_COMPILE_REQUIRED: return "VK_PIPELINE_COMPILE_REQUIRED";
  default: return "a failure";
  }
}

void failed(const char* call, VkResult r, const char* file, int line, const char* what) noexcept {
  char thread[160];
  thread_words(thread, sizeof thread);
  const char* base = file != nullptr ? std::strrchr(file, '/') : nullptr;
#ifdef _WIN32
  if (const char* b2 = file != nullptr ? std::strrchr(file, '\\') : nullptr; b2 != nullptr && (base == nullptr || b2 > base))
    base = b2;
#endif
  base = base != nullptr ? base + 1 : file != nullptr ? file : "?";
  if (g_failing.exchange(true)) {  // (a second failure, another thread: the first one says it all)
    std::fprintf(stderr, "[vk] DEVICE FAILURE (again, after the first): %s returned %d (%s) at %s:%d on %s: this thread stops too\n",
                 call_name(call).c_str(), static_cast<int>(r), result_name(r), base, line, thread);
    std::fflush(stderr);
    park();
  }
  const Doing* d = t_doing;
  const uint64_t frame = d != nullptr && d->frame != 0 ? d->frame : g_frameNow.load(std::memory_order_relaxed);
  const double lift = fzr::cover_lift_ms(), now = gfx::ms_since_process_start();
  char since[96];
  if (lift >= 0)
    std::snprintf(since, sizeof since, "%.0f ms after the cover's lift", now - lift);
  else
    std::snprintf(since, sizeof since, "the cover not lifted yet (%.0f ms after the start)", now);
  std::fprintf(stderr, "[vk] DEVICE FAILURE: %s returned %d (%s) at %s:%d on %s; %s; frame %llu%s; %s\n", call != nullptr ? call : "?",
               static_cast<int>(r), result_name(r), base, line, thread, what != nullptr ? what : "not a submit",
               static_cast<unsigned long long>(frame), d != nullptr && d->lose ? " (AURORA_VK_TRY lost: answered so, the driver not called)" : "",
               since);
  const Dev* dev = g_dev.load(std::memory_order_acquire);
  if (r == VK_ERROR_DEVICE_LOST && !(d != nullptr && d->lose))
    say_device_fault(dev);
  else if (r == VK_ERROR_DEVICE_LOST)
    std::fprintf(stderr, "[vk] device fault: not asked (a test's loss): VK_EXT_device_fault %s on this device\n",
                 dev != nullptr && dev->deviceFault ? "enabled" : "not enabled");
  if (d != nullptr && d->say != nullptr)
    d->say(d->user);
  say_recent();
  lifecheck::line("at the device failure");  // (amd-6: AURORA_VK_TRY lifecheck; nothing without it)
  std::snprintf(g_words, sizeof g_words, "%s returned %s (%d) on %s, frame %llu, %s", call_name(call).c_str(), result_name(r),
                static_cast<int>(r), dev != nullptr ? dev->props.deviceName : "the graphics card", static_cast<unsigned long long>(frame),
                since);
  g_lost.store(r == VK_ERROR_DEVICE_LOST ? 1 : 0, std::memory_order_relaxed);
  g_said.store(true, std::memory_order_release);
  std::fflush(stderr);
  // (the renderer's fatal path: aurora_present.cpp on_fatal parks this thread and stops the renderer for the run; the game's
  // thread ends the program at its frame's end with the player's message. Never exit here: lost.hpp)
  Log.fatal("the Vulkan device failed: {}; the renderer stops for the run", g_words);
}

const char* failure_words(int* lost) noexcept {
  if (!g_said.load(std::memory_order_acquire))
    return nullptr;
  if (lost != nullptr)
    *lost = g_lost.load(std::memory_order_relaxed);
  return g_words;
}

bool test_due(uint64_t frame, bool trueFrame) noexcept {
  static const bool on = vk_try("lost");
  if (!on || !trueFrame)
    return false;
  static const uint64_t at = vk_try_value("lost");
  static std::atomic<bool> s_done{false};
  static uint32_t s_after = 0;  // (true frames walked after the cover's lift; the render worker's alone)
  bool due = false;
  if (at != 0)
    due = frame >= at;
  else if (fzr::cover_lift_ms() >= 0)
    due = ++s_after >= 3;
  return due && !s_done.exchange(true);
}
}  // namespace aurora::vk::lost
namespace aurora::vk {
const char* device_failure(int* isLost) noexcept { return lost::failure_words(isLost); }  // (vk.hpp: for core.cpp, free of the Vulkan headers)
}  // namespace aurora::vk
