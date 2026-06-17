// restuff_inparadise - Lua script dumping + modding
//
// Every compiled Lua chunk in this game loads through luaL_loadbuffer:
//
//     int sub_827A5B00(lua_State* L r3, const char* buf r4, size_t size r5,
//                      const char* chunkname r6)
//
// (38+ call sites: the embedded LOOP-library chunks via the sub_8277Dxxx
// family, and the decoded .lu game scripts via the sub_82713xxx loaders).
// It is this game's equivalent of the lua_load funnel that NaughtyBear_ReStuff
// hooks. The scripts are Lua 5.1 BYTECODE (header "\x1bLuaQ", big-endian), not
// source - the on-disk assets/lu/*.lu files are a "\x05LUH" container that is
// decoded to bytecode before reaching here.
//
// Usage:
//   * Set cvar `lua_dump_originals 1` -> every loaded chunk's bytecode is
//     written to lua_dump/<chunkname> (each chunk once). Use these as the base
//     for mods.
//   * Drop a replacement at lua_mods/<chunkname> (or lua_mods/<basename>) and
//     it is injected in place of the original. Must be valid Xbox-360 Lua 5.1
//     bytecode.

#include "generated/default/restuff_inparadise_init.h"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_827A5B00);  // luaL_loadbuffer

REXCVAR_DEFINE_BOOL(lua_dump_originals, false, "Modding",
                    "Dump every loaded Lua chunk's bytecode to lua_dump/<chunkname>.");

namespace {

// Normalize a guest chunk path to a lua_mods-relative key: lowercase,
// backslashes to forward slashes, strip a leading drive ("z:/").
std::string LuaModKey(const char* path, size_t len) {
  std::string s(path, len);
  for (char& c : s) {
    if (c == '\\')
      c = '/';
    else
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (s.size() > 3 && s[1] == ':' && s[2] == '/') s.erase(0, 3);
  return s;
}

std::string LuaBasename(const std::string& key) {
  const size_t slash = key.find_last_of('/');
  return slash == std::string::npos ? key : key.substr(slash + 1);
}

std::mutex g_lua_mod_mutex;
// key -> {guest_addr, size}; {0,0} = no mod (cached so we don't re-stat).
std::unordered_map<std::string, std::pair<uint32_t, uint32_t>> g_lua_mods;

// Whether lua_mods/ exists and has at least one entry. Evaluated once: when
// there are no mods, the per-load string/mutex/file-open work is skipped
// entirely (hundreds of chunks load at startup).
bool LuaModsPresent() {
  static const bool present = [] {
    std::error_code ec;
    std::filesystem::directory_iterator it("lua_mods", ec);
    return !ec && it != std::filesystem::directory_iterator();
  }();
  return present;
}

// Loads file `rel` from lua_mods/ into guest memory; returns {addr,size} or {0,0}.
std::pair<uint32_t, uint32_t> LoadModFile(const std::string& rel) {
  std::ifstream f("lua_mods/" + rel, std::ios::binary | std::ios::ate);
  if (!f) return {0, 0};
  const std::streamsize len = f.tellg();
  if (len <= 0 || len >= (16 << 20)) return {0, 0};
  f.seekg(0);
  std::vector<char> bytes(static_cast<size_t>(len));
  if (!f.read(bytes.data(), len)) return {0, 0};
  auto* mem = rex::system::kernel_memory();
  const uint32_t addr = mem ? mem->SystemHeapAlloc(static_cast<uint32_t>(len), 0x20) : 0;
  if (!addr) {
    REXLOG_WARN("[lua] mod '{}' alloc failed", rel);
    return {0, 0};
  }
  std::memcpy(mem->TranslateVirtual<uint8_t*>(addr), bytes.data(), static_cast<size_t>(len));
  REXLOG_INFO("[lua] mod loaded '{}' ({} bytes) -> guest 0x{:08X}", rel, len, addr);
  return {addr, static_cast<uint32_t>(len)};
}

// Replacement for a normalized chunk key: full relative path first, then bare
// basename. Cached (incl. negative results).
std::pair<uint32_t, uint32_t> GetLuaReplacement(const std::string& key) {
  std::lock_guard<std::mutex> lock(g_lua_mod_mutex);
  auto it = g_lua_mods.find(key);
  if (it != g_lua_mods.end()) return it->second;
  std::pair<uint32_t, uint32_t> result = LoadModFile(key);
  if (!result.first) {
    const std::string bn = LuaBasename(key);
    if (bn != key) result = LoadModFile(bn);
  }
  g_lua_mods.emplace(key, result);
  return result;
}

void DumpLuaOriginal(const std::string& key, uint8_t* base, uint32_t buf, uint32_t size) {
  static std::mutex m;
  static std::unordered_map<std::string, int> seen;
  std::lock_guard<std::mutex> lock(m);
  if (seen[key]++) return;  // dump each chunk once
  if (!buf || !size || size > (16u << 20)) return;
  const std::filesystem::path out_path = std::filesystem::path("lua_dump") / key;
  std::error_code ec;
  std::filesystem::create_directories(out_path.parent_path(), ec);
  std::ofstream out(out_path, std::ios::binary);
  if (out) out.write(reinterpret_cast<const char*>(base + buf), size);
}

}  // namespace

// luaL_loadbuffer(L, buf, size, chunkname). buf/size are register values, so no
// byte-swap is needed (unlike the reference's lua_load, which read them from a
// guest reader struct).
REX_HOOK_RAW(sub_827A5B00) {
  const uint32_t buf = ctx.r4.u32;
  const uint32_t size = ctx.r5.u32;
  const uint32_t name_addr = ctx.r6.u32;

  const bool dump = REXCVAR_GET(lua_dump_originals);
  // Fast path: nothing to do, skip the string build / mutex / file lookups.
  if (name_addr && buf && size && (dump || LuaModsPresent())) {
    const char* path = reinterpret_cast<const char*>(base + name_addr);
    size_t len = 0;
    while (len < 256 && path[len]) ++len;
    const std::string key = LuaModKey(path, len);

    if (dump) DumpLuaOriginal(key, base, buf, size);

    if (LuaModsPresent()) {
      const auto repl = GetLuaReplacement(key);
      if (repl.first) {
        ctx.r4.u32 = repl.first;   // buf -> mod bytecode
        ctx.r5.u32 = repl.second;  // size
        REXLOG_INFO("[lua] INJECT '{}' <- {} bytes", key, repl.second);
      }
    }
  }

  __imp__sub_827A5B00(ctx, base);
}
