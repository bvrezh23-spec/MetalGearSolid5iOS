// Test commands for the macOS build only; the iOS app does not contain them.
//
// The Fox Engine scripts its missions in Lua 5.1, and the retail executable still has the Lua
// compiler. A line "cmd lua <code>" or "cmd file <path>" in the input script (input_script.cpp)
// runs a chunk in the game's own script state and prints what it returns. Chunks run on the thread
// that runs the scripts, right after one of the game's own outermost protected calls.
//
// Addresses belong to default.xex 0.0.0.17 (title 4B4E085E).

#include "mgs5_pch.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

REX_EXTERN(sub_83C954A8);  // luaL_loadstring(state, text)
REX_EXTERN(sub_83C91908);  // lua_tolstring(state, index, length)
REX_EXTERN(sub_83C91228);  // lua_settop(state, index)
REX_EXTERN(__imp__sub_83C926F0);  // lua_pcall(state, arguments, results, error function)

namespace mgs5 {
void SetFrameRate(int fps);
}

namespace {

std::mutex g_mutex;
std::vector<std::string> g_queue;
std::map<u32, unsigned> g_states;  // script states seen, with their calls
u32 g_state = 0;                   // the state commands run in: the one called most

std::string Text(uint8_t* base, u32 address, size_t limit) {
  std::string text;
  while (address && text.size() < limit) {
    const char c = static_cast<char>(REX_LOAD_U8(address + text.size()));
    if (!c) break;
    text += c;
  }
  return text;
}

u32 Top(uint8_t* base, u32 state) {
  return (REX_LOAD_U32(state + 8) - REX_LOAD_U32(state + 12)) / 16;
}

void RunLua(PPCContext& ctx, uint8_t* base, u32 state, const std::string& code) {
  constexpr u32 kRoom = 24 * 1024;  // of the running thread's stack, far below its frames
  if (code.size() > kRoom - 2048) {
    std::fprintf(stderr, "lua: chunk too long\n");
    return;
  }
  const PPCContext saved = ctx;
  const u32 top = Top(base, state);
  ctx.r1.u64 -= kRoom;
  const u32 text = ctx.r1.u32 + 1024;
  for (size_t i = 0; i <= code.size(); ++i) {
    REX_STORE_U8(text + i, i < code.size() ? code[i] : 0);
  }
  ctx.r3.u64 = state;
  ctx.r4.u64 = text;
  sub_83C954A8(ctx, base);
  const char* step = "compile error";
  if (ctx.r3.u32 == 0) {
    ctx.r3.u64 = state;
    ctx.r4.u64 = 0;
    ctx.r5.s64 = -1;
    ctx.r6.u64 = 0;
    __imp__sub_83C926F0(ctx, base);
    step = ctx.r3.u32 ? "error" : "ok";
  }
  std::string answer;
  if (Top(base, state) > top) {
    ctx.r3.u64 = state;
    ctx.r4.s64 = -1;
    ctx.r5.u64 = 0;
    sub_83C91908(ctx, base);
    answer = Text(base, ctx.r3.u32, 200000);
  }
  std::fprintf(stderr, "lua %s: %s\n", step, answer.c_str());
  ctx.r3.u64 = state;
  ctx.r4.u64 = top;
  sub_83C91228(ctx, base);
  ctx = saved;
}

}  // namespace

void QueueTestCommand(const std::string& text) {
  std::lock_guard guard(g_mutex);
  g_queue.push_back(text);
}

REX_HOOK_RAW(sub_83C926F0) {
  const u32 state = ctx.r3.u32;
  const bool outermost = REX_LOAD_U16(state + 52) == 0;
  __imp__sub_83C926F0(ctx, base);
  if (!outermost) {
    return;
  }
  std::vector<std::string> queue;
  {
    std::lock_guard guard(g_mutex);
    if (const unsigned calls = ++g_states[state]; !g_state || calls > g_states[g_state]) {
      g_state = state;
    }
    if (state == g_state) {
      queue.swap(g_queue);
    }
  }
  for (const std::string& text : queue) {
    if (text.starts_with("lua ")) {
      RunLua(ctx, base, state, text.substr(4));
    } else if (text.starts_with("file ")) {
      std::ifstream file(text.substr(5));
      RunLua(ctx, base, state, {std::istreambuf_iterator<char>(file), {}});
    } else if (text.starts_with("stall ")) {  // what a long shader build does to this thread
      std::this_thread::sleep_for(std::chrono::seconds(std::atoi(text.c_str() + 6)));
    } else if (text.starts_with("fps ")) {
      mgs5::SetFrameRate(std::atoi(text.c_str() + 4));
    } else if (text.starts_with("peek ")) {  // peek <address> [words]
      char* end = nullptr;
      const u32 address = std::strtoul(text.c_str() + 5, &end, 16);
      const int words = std::max(1, std::atoi(end));
      std::string line;
      for (int i = 0; i < words; ++i) {
        char word[12];
        std::snprintf(word, sizeof(word), " %08X", unsigned(REX_LOAD_U32(address + i * 4)));
        line += word;
      }
      std::fprintf(stderr, "lua ok: %08X:%s\n", address, line.c_str());
    } else if (text == "states") {
      std::lock_guard guard(g_mutex);
      for (const auto& [address, calls] : g_states) {
        std::fprintf(stderr, "lua state %08X: %u calls\n", address, calls);
      }
    }
  }
}
