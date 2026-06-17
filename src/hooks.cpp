// restuff_inparadise - gameplay hooks: coins (cash) / XP / score
//
// Coins (the in-level "cash"/"gold" the player collects) are added by the
// AddCash core:
//
//     int sub_82419150(obj r3, int amount r4)   // *(obj+0x68) += amount
//
// This is the function the HUD coin counter actually reflects (CollectGold /
// GoldCollectedMsg funnel into it). The amount is an INTEGER in r4.
//
// XP / other "currency" attributes go through a separate float-based system:
//
//     float* sub_823AE728(list r3, int currencyType r4, double amount f1, ...)
//
// kept here for logging so we can identify the XP type id. Score is an
// event-based core (sub_822AAD70) - logged for now.
//
// Override each with REX_HOOK_RAW: scale the amount (multiplier cheat) and/or
// log, then call the original via __imp__. Multipliers default to 1.0 and
// logging defaults ON.

#include "generated/default/restuff_inparadise_init.h"

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

// Originals (real recompiled bodies; the weak `sub_*` aliases are overridden
// by the strong definitions below).
extern "C" REX_FUNC(__imp__sub_82419150);  // AddCash core
extern "C" REX_FUNC(__imp__sub_823AE728);  // currency attribute add
extern "C" REX_FUNC(__imp__sub_8242A518);  // score event processor (combat + script converge here)
extern "C" REX_FUNC(__imp__sub_823CDDB0);  // results-screen experience reader

// --- Tunables -------------------------------------------------------------
REXCVAR_DEFINE_BOOL(cheat_log_grants, true, "Cheats",
                    "Log raw coin/XP/score grant arguments");

REXCVAR_DEFINE_DOUBLE(cheat_coin_mult, 1.0, "Cheats",
                      "Multiplier applied to coin/cash gains");
REXCVAR_DEFINE_DOUBLE(cheat_xp_mult, 1.0, "Cheats",
                      "Multiplier applied to XP/experience gains");
REXCVAR_DEFINE_DOUBLE(cheat_score_mult, 1.0, "Cheats",
                      "Multiplier applied to score gains");
REXCVAR_DEFINE_DOUBLE(cheat_xp_set, -1.0, "Cheats",
                      "Set player experience to this value at the results screen (-1 = off)");

// Cash field offset within the character/inventory object (sub_82419150).
static constexpr uint32_t kCashFieldOffset = 104;  // 0x68

// XP/experience currencyType id (sub_823AE728 r4). This is the id the results
// screen (sub_823CDDB0) searches for as "experience" in the player attribute
// list. XP is awarded at the level-end results screen, so this hook should fire
// there (not during play).
static constexpr uint32_t kTypeExperience = static_cast<uint32_t>(-163934147);

// --- Coins: AddCash core --------------------------------------------------
// sub_82419150(obj r3, int amount r4): *(obj + 0x68) += amount.
REX_HOOK_RAW(sub_82419150) {
  const uint32_t obj = ctx.r3.u32;
  const int32_t amount = ctx.r4.s32;
  const double mult = REXCVAR_GET(cheat_coin_mult);
  const bool log = REXCVAR_GET(cheat_log_grants);

  const int32_t before =
      (log && obj) ? static_cast<int32_t>(REX_LOAD_U32(obj + kCashFieldOffset)) : 0;

  int32_t applied = amount;
  if (mult != 1.0) {
    applied = static_cast<int32_t>(static_cast<double>(amount) * mult);
    ctx.r4.s32 = applied;  // callee clobbers r4, so capture the value first
  }

  __imp__sub_82419150(ctx, base);

  if (log) {
    const int32_t after = obj ? static_cast<int32_t>(REX_LOAD_U32(obj + kCashFieldOffset)) : 0;
    REXLOG_INFO("[cheat] cash +{} x{} (applied +{}) balance {}->{}", amount, mult, applied, before,
                after);
  }
}

// --- XP / other currency: attribute add (log + XP scaling) ----------------
REX_HOOK_RAW(sub_823AE728) {
  const uint32_t currency_type = ctx.r4.u32;
  const double amount = ctx.f1.f64;

  double mult = 1.0;
  const char* what = "currency";
  if (currency_type == kTypeExperience) {
    mult = REXCVAR_GET(cheat_xp_mult);
    what = "xp";
  }

  if (REXCVAR_GET(cheat_log_grants) && amount != 0.0) {
    REXLOG_INFO("[cheat] grant {} type=0x{:08X} amount={} x{}", what, currency_type, amount, mult);
  }

  if (mult != 1.0) {
    ctx.f1.f64 = amount * mult;
  }

  __imp__sub_823AE728(ctx, base);
}

// --- Score: event processor (all score converges here) --------------------
// sub_8242A518(manager r3, name r4, event** a3=r5, ...). The per-event score
// value lives in the event struct at *(*a3 + 16) and is returned as the score.
// Combat (sub_823A3098/sub_823ABD80) and script (via sub_8242C020) both call
// this, so scaling event+16 multiplies every score gain.
static constexpr uint32_t kScoreValueOffset = 16;
REX_HOOK_RAW(sub_8242A518) {
  const uint32_t evpp = ctx.r5.u32;                            // a3
  const uint32_t event = evpp ? REX_LOAD_U32(evpp) : 0;        // *a3
  const int32_t value = event ? static_cast<int32_t>(REX_LOAD_U32(event + kScoreValueOffset)) : 0;
  const double mult = REXCVAR_GET(cheat_score_mult);

  if (REXCVAR_GET(cheat_log_grants) && value != 0) {
    REXLOG_INFO("[cheat] score value={} x{}", value, mult);
  }

  if (event && mult != 1.0 && value != 0) {
    REX_STORE_U32(event + kScoreValueOffset,
                  static_cast<uint32_t>(static_cast<int32_t>(static_cast<double>(value) * mult)));
  }

  __imp__sub_8242A518(ctx, base);
}

// --- XP / experience: direct-inflate at the results screen ----------------
// Experience is a persistent player attribute, not granted through any currency
// path we can hook; the results screen (sub_823CDDB0) only reads it. So we set
// it directly here. The reader resolves the player object as
//   player = *(0x82EC0760);  attr_list = { *(player+24), *(player+28) }
// (sub_8234DA98(x) just returns x+16, and the list lives at +8/+12 of that),
// with 8-byte entries {type, float value}; experience is the kTypeExperience
// entry. Setting (not multiplying) keeps it idempotent across repeated calls.
static constexpr uint32_t kPlayerObjectGlobal = 0x82EC0760u;
REX_HOOK_RAW(sub_823CDDB0) {
  const double target = REXCVAR_GET(cheat_xp_set);
  if (target >= 0.0) {
    const uint32_t player = REX_LOAD_U32(kPlayerObjectGlobal);
    if (player) {
      const uint32_t v4 = player + 16;
      const uint32_t begin = REX_LOAD_U32(v4 + 8);
      const uint32_t end = REX_LOAD_U32(v4 + 12);
      bool found = false;
      uint32_t e = begin;
      for (int guard = 0; e && e != end && guard < 4096; e += 8, ++guard) {
        if (REX_LOAD_U32(e) == kTypeExperience) {
          const float nv = static_cast<float>(target);
          uint32_t bits;
          std::memcpy(&bits, &nv, sizeof(bits));
          REX_STORE_U32(e + 4, bits);
          found = true;
          break;
        }
      }
      if (REXCVAR_GET(cheat_log_grants)) {
        REXLOG_INFO("[cheat] xp set -> {} (player=0x{:08X} found={})", target, player, found);
      }
    }
  }

  __imp__sub_823CDDB0(ctx, base);
}
