// Metal Gear Solid V: The Phantom Pain: game-specific host code.
//
// Every address belongs to default.xex 0.0.0.17 of Disc 2 (title 4B4E085E, media 1395B6F2).

#include "mgs5_pch.h"

#include <sched.h>
#include <time.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_set>

#include <rex/logging/log_category.h>

namespace {

using Clock = std::chrono::steady_clock;

void SleepMicroseconds(long microseconds) {
  const timespec pause = {0, microseconds * 1000};
  nanosleep(&pause, nullptr);
}

}  // namespace

// The XDK Direct3D library waits for the GPU (ring buffer space, fences) in loops that call
// sub_83C33948 with a wait record its callers keep on their stack. It pauses with 32 db16cyc
// instructions, checks for a GPU hang, and returns 1 to keep waiting. The pause translates to
// nothing, so a waiting thread would spin a whole core. A check that says "keep waiting" yields
// during the first millisecond of a wait, so short waits end as soon as the GPU catches up, and
// sleeps 0.1 ms at a time after that. Checks more than 1 ms apart belong to different waits.
REX_EXTERN(__imp__sub_83C33948);
REX_HOOK_RAW(sub_83C33948) {
  thread_local u32 wait_record = 0;
  thread_local Clock::time_point wait_started;
  thread_local Clock::time_point last_check;
  const u32 record = ctx.r3.u32;
  __imp__sub_83C33948(ctx, base);
  if (ctx.r3.u32 == 0) {
    wait_record = 0;
    return;
  }
  const auto now = Clock::now();
  if (record != wait_record || now - last_check > std::chrono::milliseconds(1)) {
    wait_record = record;
    wait_started = now;
  }
  if (now - wait_started < std::chrono::milliseconds(1)) {
    sched_yield();
  } else {
    SleepMicroseconds(100);
  }
  last_check = Clock::now();
}

// Thread names. The game names its threads from outside (the SetThreadName exception through
// RaiseException, sub_83C22D50). In the runtime a new thread stores its own first name before it
// enters guest code; when both happen at the same moment, the same string is freed twice and the
// app aborts. Names only serve debuggers, so one that arrives before the thread has reached its
// XAPI entry (sub_83C2D4F8) is dropped.
namespace {
std::mutex g_thread_lock;
std::unordered_set<u32> g_started_threads;
}  // namespace

// Called by the hosts before the title starts: Xenith runs it more than once in one process.
void ResetGameFixes() {
  std::lock_guard guard(g_thread_lock);
  g_started_threads.clear();
}

REX_EXTERN(__imp__sub_83C2D4F8);
REX_HOOK_RAW(sub_83C2D4F8) {
  const u32 thread = REX_LOAD_U32(ctx.r13.u32 + 256);
  {
    std::lock_guard guard(g_thread_lock);
    g_started_threads.insert(REX_LOAD_U32(thread + 332));
  }
  __imp__sub_83C2D4F8(ctx, base);
}

REX_EXTERN(__imp__sub_83C22D50);
REX_HOOK_RAW(sub_83C22D50) {
  constexpr u32 kSetThreadName = 0x406D1388;
  if (ctx.r3.u32 == kSetThreadName && ctx.r6.u32 != 0 && REX_LOAD_U32(ctx.r6.u32) == 0x1000) {
    const u32 target = REX_LOAD_U32(ctx.r6.u32 + 8);
    if (target != ~u32{0}) {
      std::lock_guard guard(g_thread_lock);
      if (!g_started_threads.contains(target)) {
        return;
      }
    }
  }
  __imp__sub_83C22D50(ctx, base);
}

// XContentCreate (sub_83C21C30: user, drive name, content, flags, ...; the overlapped is the first
// argument on the stack). With an overlapped the runtime opens the package after this has returned
// and reads the drive name only then, but the name is in the caller's stack frame. So the call
// comes back when the package is open.
REX_EXTERN(__imp__sub_83C21C30);
REX_HOOK_RAW(sub_83C21C30) {
  constexpr u32 kPending = 997;
  const u32 overlapped = REX_LOAD_U32(ctx.r1.u32 + 84);
  __imp__sub_83C21C30(ctx, base);
  if (ctx.r3.u32 != kPending || overlapped == 0) {
    return;
  }
  const auto start = Clock::now();
  while (REX_LOAD_U32(overlapped) == kPending) {
    if (Clock::now() - start > std::chrono::seconds(60)) {
      REXLOG_WARN("XContentCreate did not finish in 60 s");
      break;
    }
    SleepMicroseconds(1000);
  }
}

// The engine's job threads, and the main thread while it waits for them, look for a job and give up
// their time slice (SwitchToThread, sub_83C20E00) when there is none; its locks do the same. On the
// console that let other threads run; here the four job threads each kept about a third of a core
// busy in a still menu. Yields that follow each other closely belong to one wait: for its first
// 0.1 ms they stay yields, after that each one sleeps 50 us.
REX_EXTERN(__imp__sub_83C20E00);
REX_HOOK_RAW(sub_83C20E00) {
  thread_local Clock::time_point wait_started;
  thread_local Clock::time_point last_yield;
  const auto now = Clock::now();
  if (now - last_yield > std::chrono::microseconds(300)) {
    wait_started = now;
  }
  if (now - wait_started < std::chrono::microseconds(100)) {
    __imp__sub_83C20E00(ctx, base);
  } else {
    SleepMicroseconds(50);
    ctx.r3.u64 = 1;
  }
  last_yield = Clock::now();
}

// The frame rate. The game measures the time each frame took and runs at the same speed at any rate.
// A console held it near 30 FPS; here it would go up to 60, unevenly, and heat the phone. So each
// pass of the main loop starts its clock step (sub_822BA878) no sooner than one frame after the
// last one: 1/30 s, or 1/60 s, the Frame Rate setting. At 30 FPS Direct3D is also asked to keep
// each picture up for two refreshes (sub_83C3A188 below); with the game's own choice, 20 to 25
// pictures in 300 stayed for three and as many for one. The loop runs half a millisecond short of the frame, so that the
// display sets the pace and not two clocks. MGS5_FRAME_RATE sets the rate on the Mac.
namespace mgs5 {
void SetFrameRate(int fps);
}

namespace {
std::atomic<int> g_frame_rate = 30;
}  // namespace

void mgs5::SetFrameRate(int fps) {
  g_frame_rate = fps;
}

REX_EXTERN(__imp__sub_822BA878);
REX_HOOK_RAW(sub_822BA878) {
  static Clock::time_point next;
  if (const int fps = g_frame_rate; fps > 0) {
    const auto frame = std::chrono::nanoseconds(1'000'000'000 / fps - 500'000);
    const auto now = Clock::now();
    if (now < next) {
      std::this_thread::sleep_until(next);
      next += frame;
    } else {
      // Late. A little is caught up by the next pass, more is let go.
      next = now - next < frame / 2 ? next + frame : now + frame;
    }
  }
  __imp__sub_822BA878(ctx, base);
}

// Direct3D's hand-over of a finished picture (device, flags). Device +14000 is the present interval
// the game has set: 1, 2 or (0x80000000) none, which shows a late picture at once.
namespace {
std::atomic<u32> g_asked_one = 0, g_asked_two = 0, g_asked_none = 0;
}  // namespace

REX_EXTERN(__imp__sub_83C3A188);
REX_HOOK_RAW(sub_83C3A188) {
  const u32 interval = ctx.r3.u32 + 14000;
  const u32 asked = REX_LOAD_U32(interval);
  ++(asked <= 1 ? g_asked_one : asked == 2 ? g_asked_two : g_asked_none);
  const int fps = g_frame_rate;
  REX_STORE_U32(interval, fps == 30 ? 2 : fps == 60 ? 1 : asked);
  __imp__sub_83C3A188(ctx, base);
  REX_STORE_U32(interval, asked);
}

// Direct3D's swap scheduler, called from the graphics interrupt. It keeps the refresh a picture is
// for in the device at +16960. One log line for every 300 pictures: how long each stayed up.
REX_EXTERN(__imp__sub_83C39880);
REX_HOOK_RAW(sub_83C39880) {
  static u32 previous = 0, pictures = 0;
  static std::array<u32, 6> held = {};
  const u32 global = REX_LOAD_U32(REX_LOAD_U32(0x82000000 + 2388));
  __imp__sub_83C39880(ctx, base);
  const u32 refresh = REX_LOAD_U32(global + 16960);
  ++held[std::min<u32>(refresh - previous, 5)];
  previous = refresh;
  if (++pictures % 300 == 0) {
    REXLOG_INFO("Pacing: refreshes per picture: one {}, two {}, three {}, four {}, more {}; the game "
                "asked for one {}, two {}, none {}",
                held[1] + held[0], held[2], held[3], held[4], held[5], g_asked_one.exchange(0),
                g_asked_two.exchange(0), g_asked_none.exchange(0));
    held.fill(0);
  }
}
