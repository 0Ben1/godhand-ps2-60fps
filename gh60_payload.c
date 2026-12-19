// =============================================================================
// God Hand (SLUS-21503) PS2 ISO Native MIPS R5900 60 FPS Patch & Parity Module
// Ported 1:1 from ps3-port/platform/ps3_sixty_fps.cpp (origin: path-b/compat/
// SixtyFpsAudit.cpp + BridgeVK.cpp) for real PS2 EE / PS3 ps2_netemu / PCSX2.
//
// Linked at 0x01FF3000..0x01FF7FFF (32 KiB carved cleanly from top of Heap 2;
// private 12 KiB hook-frame stack at 0x01FF8000..0x01FFB000).
// Pure single-precision MIPS-II freestanding C (zero double, zero libm/libc).
// =============================================================================

#include <stdint.h>

#define GH60_POOL_BASE      0x01FF7400u  // 16 x 0x2C0 RegFrames (0x01FF7400..0x01FFA000)
#define GH60_FRAME_SAVE     0x01FFA000u  // dedicated RegFrame for gh60_frame_stub
#define GH60_C_STACK_TOP    0x01FFAFE0u  // 3.25 KiB private C hook stack (with 32B O32 arg area)

typedef struct Gh60Header {
    volatile float    speed_float;       // +0x00 (0x01FF3000): 0.5f in 60fps gameplay, 1.0f in 30fps/cutscene
    volatile uint32_t enabled;           // +0x04 (0x01FF3004): 1 = 60fps enabled at boot, toggled via L3+R3
    volatile uint32_t active_slots;      // +0x08 (0x01FF3008): live allocated RegFrame pool slots (0..16)
    volatile uint32_t prev_l3r3;         // +0x0C (0x01FF300C): previous L3+R3 combo state
    volatile uint32_t parity_tick;       // +0x10 (0x01FF3010): incremented once per gameLoop
    volatile uint32_t frame_count;       // +0x14 (0x01FF3014): outer main loop frame counter
    volatile uint32_t toggle_count;      // +0x18 (0x01FF3018): number of L3+R3 toggles
    volatile uint32_t last_div;          // +0x1C (0x01FF301C): last observed 0x00747A09 divider
    volatile uint32_t cam_unblock_count; // +0x20 (0x01FF3020): CAM_WAIT_UNBLOCK triggers
    volatile uint32_t magic;             // +0x24 (0x01FF3024): 'GH60' (0x30364847)
    volatile uint32_t gameloop_count;    // +0x28 (0x01FF3028): cGame_gameLoop invocations
    volatile uint32_t motion_comp_count; // +0x2C (0x01FF302C): enemy motStep 2.0x compensations
} Gh60Header;

__attribute__((section(".gh60_hdr"), used, aligned(16)))
Gh60Header gh60_header = {
    0.5f,                // speed_float
    1u,                  // enabled (60 FPS ON at boot)
    0u,                  // active_slots
    0u,                  // prev_l3r3
    0u,                  // parity_tick
    0u,                  // frame_count
    0u,                  // toggle_count
    2u,                  // last_div
    0u,                  // cam_unblock_count
    0x30364847u,         // magic 'GH60'
    0u,                  // gameloop_count
    0u,                  // motion_comp_count
};

// Matches gh60_trampoline.S RegFrame layout (0x2C0 = 704 bytes, 16-byte aligned)
typedef struct RegFrame {
    uint32_t gpr[32][4];   // +0x000..+0x1FF: 128-bit sq/lq save of $0..$31 (lo32 is gpr[r][0])
    float    fpr[32];      // +0x200..+0x27F: 32-bit swc1/lwc1 save of $f0..$f31
    uint32_t hi;           // +0x280
    uint32_t lo;           // +0x284
    uint32_t hook_id;      // +0x288
    uint32_t in_use;       // +0x28C: 0 = free pool slot, 1 = allocated
    uint32_t user[12];     // +0x290..+0x2BF: per-invocation pre->post scratch
} RegFrame;

// Return modes from gh60_pre_hook:
//   0 = CALL_ORIG_THEN_POST (save frame ptr on thread $sp, run orig_F, then gh60_post_hook)
//   1 = SKIP_ORIG           (release frame now, return directly to caller with frame->$v0/$f0)
//   2 = TAIL_CALL_ORIG      (release frame now, keep $sp/$ra untouched, tail-jump to orig_F!)
#define GH60_ACT_POST 0u
#define GH60_ACT_SKIP 1u
#define GH60_ACT_TAIL 2u

enum HookId {
    HK_GAME_LOOP             = 0,
    HK_EM_MANAGE_MAIN        = 1,
    HK_SET_MOTION_INFO       = 2,
    HK_SET_MOTION_STEP       = 3,
    HK_MOVE_MOTION           = 4,
    HK_MOTION_SEQ_CTR        = 5,
    HK_SET_HIT_STOP          = 6,
    HK_MOVE_EFFECT           = 7,
    HK_ESP_WOBBLE            = 8,
    HK_TIMED_BUTTON_TICK     = 9,
    HK_ACTION_BUTTON_CHECK   = 10,
    HK_CLASS_FADE            = 11,
    HK_FADE_OVERLAY          = 12,
    HK_ROULETTE_UPDATE       = 13,
    HK_ROULETTE_SPIN1        = 14,
    HK_ROULETTE_SPIN2        = 15,
    HK_PLAYER_ROULETTE_STATE = 16,
    HK_ENEMY_HIT_STUN        = 17,
    HK_SLOT_COOLDOWN         = 18,
    HK_START_STUN            = 19,
    HK_CAMERA_VIB            = 20,
    HK_ENEMY_BACK_JUMP       = 21,
    HK_ENEMY_ST11            = 22,
    HK_SCENARIO_MOVE         = 23,
    HK_TASK_WORK_STEP        = 24,
    HK_SCENARIO_IS_CAM_END   = 25, // handled completely in pre-hook (skip_orig = 1)
    HK_MASH_10F720           = 26,
    HK_MASH_1162C0           = 27,
    HK_MASH_116A88           = 28,
    HK_MASH_1179C8           = 29,
    HK_MASH_118158           = 30,
    HK_MASH_118690           = 31,
    HK_MASH_118B68           = 32,
    HK_MASH_1191A0           = 33,
    HK_MASH_119750           = 34,
    HK_MASH_119BF0           = 35,
    HK_MASH_11FD10           = 36,
    HK_COUNT                 = 37
};

// God Hand (SLUS-21503) fixed EE RAM addresses
#define K_RDRAM_SIZE            0x02000000u
#define K_ADDR_FRAME_DIVIDER    0x00747A09u // u8: 2=30fps, 1=60fps
#define K_ADDR_GLOBAL_SPEED     0x00747A14u // f32: global speed multiplier
#define K_ADDR_GAME_FLAGS       0x00747A84u // u32: 0x20000000=cutscene, 0x20000=effSlow
#define K_ADDR_PLAYER_PTR       0x00747A94u // u32: Getplayer() -> cPl*
#define K_ADDR_PAD_EDGE         0x007474A8u // u32: newly-pressed bitmask (0xF0=face)
#define K_ADDR_EFFECT_RATE      0x00741DC0u // f32: effect rate
#define K_ADDR_MOTCAM_END_FLAG  0x00463964u // cCamManager + cMotCamera + 0x3e4
#define K_ADDR_ACTIVE_CAM_CLASS 0x00464078u // cCamManager + 0x1028 (bit 0x4 = cMotCamera)
#define K_ADDR_EM_MGR_SPEED548  (0x005864F0u + 0x548u)
#define K_ADDR_ACTION_BTN_MGR   0x00568288u
#define K_ADDR_PAD0_STATUS      0x005E8240u // u8: 0 = OK
#define K_ADDR_PAD0_BUTTONS     0x005E8242u // u16: active-HIGH DS2 bits (0x0002=L3, 0x0004=R3)
#define K_ADDR_PAD0_CONN_FLAGS  0x005E8294u // u32: bit 0 = connected

#define K_MASH_TIMER_568        (1u << 0)
#define K_MASH_TIMER_56A        (1u << 1)
#define K_MASH_TIMER_15BC       (1u << 2)
#define K_MASH_TIMER_15C0       (1u << 3)
#define K_MASH_PAD_15C0         4.0f

#define K_MAX_TRACKED_ENEMIES   64u
#define K_MAX_ACTORS            32u

typedef struct ActorStepTrack {
    uint32_t obj;
    uint32_t setStepRa;
    float    emMgrStepVal;
    uint32_t stepWasHalvedByEmMgr;
    uint32_t lastSeenTick;
} ActorStepTrack;

// Static state in .bss (pre-zeroed in ELF file image)
static int32_t        g_scenarioMoveDepth;
static uint32_t       g_enemyCompObj;
static uint32_t       g_activeEnemies[K_MAX_TRACKED_ENEMIES];
static uint32_t       g_activeEnemyCount;
static ActorStepTrack g_actors[K_MAX_ACTORS];

// Non-reentrant gameLoop RouletteActionTimerGuard state
static uint32_t g_rlActAddrs[16];
static uint16_t g_rlActPrev[16];
static int32_t  g_rlActCount;

static inline uint32_t f2u(float f) {
    union { float f; uint32_t u; } v;
    v.f = f;
    return v.u;
}

static inline float u2f(uint32_t u) {
    union { float f; uint32_t u; } v;
    v.u = u;
    return v.f;
}

static inline float gh_fabsf(float x) {
    return u2f(f2u(x) & 0x7FFFFFFFu);
}

static inline int gh_isfinite(float x) {
    return (f2u(x) & 0x7F800000u) != 0x7F800000u;
}

static inline int validRange(uint32_t addr, uint32_t len) {
    return addr >= 0x00001000u && addr <= (K_RDRAM_SIZE - len);
}

static inline uint8_t readU8(uint32_t addr) {
    return validRange(addr, 1u) ? *(volatile uint8_t *)addr : 0u;
}

static inline uint16_t readU16(uint32_t addr) {
    return (validRange(addr, 2u) && ((addr & 1u) == 0u)) ? *(volatile uint16_t *)addr : 0u;
}

static inline uint32_t readU32(uint32_t addr) {
    return (validRange(addr, 4u) && ((addr & 3u) == 0u)) ? *(volatile uint32_t *)addr : 0u;
}

static inline int32_t readI32(uint32_t addr) {
    return (int32_t)readU32(addr);
}

static inline float readF32(uint32_t addr) {
    if (!validRange(addr, 4u) || ((addr & 3u) != 0u))
        return 0.0f;
    float v = *(volatile float *)addr;
    return gh_isfinite(v) ? v : 0.0f;
}

static inline void writeU8(uint32_t addr, uint8_t v) {
    if (validRange(addr, 1u))
        *(volatile uint8_t *)addr = v;
}

static inline void writeU16(uint32_t addr, uint16_t v) {
    if (validRange(addr, 2u) && ((addr & 1u) == 0u))
        *(volatile uint16_t *)addr = v;
}

static inline void writeU32(uint32_t addr, uint32_t v) {
    if (validRange(addr, 4u) && ((addr & 3u) == 0u))
        *(volatile uint32_t *)addr = v;
}

static inline void writeI32(uint32_t addr, int32_t v) {
    writeU32(addr, (uint32_t)v);
}

static inline void writeF32(uint32_t addr, float v) {
    if (validRange(addr, 4u) && ((addr & 3u) == 0u) && gh_isfinite(v))
        *(volatile float *)addr = v;
}

static inline int isSixtyFpsActive(void) {
    return gh60_header.enabled != 0u && *(volatile uint8_t *)K_ADDR_FRAME_DIVIDER == 1u;
}

static inline int isOddParityTick(void) {
    return (gh60_header.parity_tick & 1u) != 0u;
}

static void gh60_update_divider(void) {
    uint32_t flags = readU32(K_ADDR_GAME_FLAGS);
    int inCutscene = (flags & 0x20000000u) != 0u;
    uint8_t curDiv = *(volatile uint8_t *)K_ADDR_FRAME_DIVIDER;

    if (gh60_header.enabled != 0u) {
        if (curDiv != 0u) {
            curDiv = inCutscene ? 2u : 1u;
            *(volatile uint8_t *)K_ADDR_FRAME_DIVIDER = curDiv;
        }
    } else {
        if (curDiv == 1u) {
            curDiv = 2u;
            *(volatile uint8_t *)K_ADDR_FRAME_DIVIDER = curDiv;
        }
    }
    gh60_header.last_div = (uint32_t)curDiv;
    gh60_header.speed_float = (gh60_header.enabled != 0u && curDiv == 1u) ? 0.5f : 1.0f;
}

// Called once per outer main() frame via hook at 0x0030AC38
void gh60_on_frame(void) {
    gh60_header.frame_count++;

    uint32_t padConn = readU32(K_ADDR_PAD0_CONN_FLAGS);
    uint8_t  padStat = readU8(K_ADDR_PAD0_STATUS);
    uint16_t btns    = readU16(K_ADDR_PAD0_BUTTONS);
    uint32_t l3r3    = ((padConn & 1u) != 0u && padStat == 0u && ((btns & 0x0006u) == 0x0006u)) ? 1u : 0u;

    if (l3r3 != 0u && gh60_header.prev_l3r3 == 0u) {
        gh60_header.enabled ^= 1u;
        gh60_header.toggle_count++;
    }
    gh60_header.prev_l3r3 = l3r3;

    gh60_update_divider();
}

static int isEmMgrHalvedSetStepRa(uint32_t ra) {
    if (ra == 0x00290590u || ra == 0x0027BBD4u || ra == 0x0027E0F4u ||
        ra == 0x0027F1F8u || ra == 0x002819B0u || ra == 0x001A5578u ||
        ra == 0x001AA200u || ra == 0x001AF0C8u || ra == 0x001B8388u ||
        ra == 0x001CB068u || ra == 0x001CB438u || ra == 0x001CB854u ||
        ra == 0x001CB8ECu || ra == 0x001CB9BCu || ra == 0x001CEF60u) {
        return 1;
    }
    return 0;
}

static void refreshActiveEnemies(uint32_t emMgr) {
    if (!validRange(emMgr, 0x550u)) {
        g_activeEnemyCount = 0u;
        return;
    }
    uint32_t count = 0u;
    uint32_t node = readU32(emMgr + 0x500u);
    for (uint32_t step = 0u; step < K_MAX_TRACKED_ENEMIES && validRange(node, 12u); ++step) {
        uint32_t emObj = readU32(node + 0x08u);
        if (validRange(emObj, 0x450u)) {
            int dup = 0;
            for (uint32_t j = 0u; j < count; ++j) {
                if (g_activeEnemies[j] == emObj) {
                    dup = 1;
                    break;
                }
            }
            if (!dup)
                g_activeEnemies[count++] = emObj;
        }
        uint32_t next = readU32(node + 0x04u);
        if (next == node)
            break;
        node = next;
    }
    g_activeEnemyCount = count;
}

static int isActiveEnemy(uint32_t obj) {
    if (obj == 0u || g_activeEnemyCount == 0u)
        return 0;
    for (uint32_t i = 0u; i < g_activeEnemyCount; ++i) {
        if (g_activeEnemies[i] == obj)
            return 1;
    }
    return 0;
}

static ActorStepTrack *findOrAllocActor(uint32_t obj) {
    if (obj == 0u)
        return (ActorStepTrack *)0;
    int freeIdx = -1;
    int oldestIdx = 0;
    uint32_t oldestTick = g_actors[0].lastSeenTick;
    uint32_t now = gh60_header.parity_tick;
    for (uint32_t i = 0u; i < K_MAX_ACTORS; ++i) {
        if (g_actors[i].obj == obj) {
            g_actors[i].lastSeenTick = now;
            return &g_actors[i];
        }
        if (g_actors[i].obj == 0u && freeIdx < 0)
            freeIdx = (int)i;
        if ((int32_t)(g_actors[i].lastSeenTick - oldestTick) < 0) {
            oldestTick = g_actors[i].lastSeenTick;
            oldestIdx = (int)i;
        }
    }
    int idx = (freeIdx >= 0) ? freeIdx : oldestIdx;
    g_actors[idx].obj = obj;
    g_actors[idx].setStepRa = 0u;
    g_actors[idx].emMgrStepVal = 0.0f;
    g_actors[idx].stepWasHalvedByEmMgr = 0u;
    g_actors[idx].lastSeenTick = now;
    return &g_actors[idx];
}

static int shouldCompensateEnemyMotion(uint32_t obj, int isGene, float stepVal) {
    if (isGene || obj == 0u)
        return 0;
    if (!isSixtyFpsActive())
        return 0;
    if (g_enemyCompObj == obj)
        return 0;

    float absStep = gh_fabsf(stepVal);
    if (absStep <= 0.0001f || absStep > 0.55f)
        return 0;

    if (isActiveEnemy(obj)) {
        for (uint32_t i = 0u; i < K_MAX_ACTORS; ++i) {
            if (g_actors[i].obj == obj) {
                if (g_actors[i].stepWasHalvedByEmMgr != 0u)
                    return gh_fabsf(absStep - gh_fabsf(g_actors[i].emMgrStepVal)) < 0.002f;
                if (g_actors[i].setStepRa != 0u)
                    return 0;
                break;
            }
        }
        return absStep <= 0.505f;
    }

    if (!validRange(obj, 0x5B0u))
        return 0;
    float emMgrSpd548 = readF32(K_ADDR_EM_MGR_SPEED548);
    if (emMgrSpd548 < 0.45f || emMgrSpd548 > 0.55f)
        return 0;
    float globSpd = readF32(K_ADDR_GLOBAL_SPEED);
    float expectedHalved = emMgrSpd548 * globSpd;
    float spd5a8 = readF32(obj + 0x5A8u);
    if (spd5a8 <= 0.0001f || gh_fabsf(absStep - spd5a8) >= 0.002f)
        return 0;
    if (gh_fabsf(spd5a8 - expectedHalved) < 0.002f)
        return 1;
    if (globSpd < 0.99f && globSpd > 0.01f &&
        gh_fabsf(spd5a8 - expectedHalved * globSpd) < 0.002f)
        return 1;
    return 0;
}

static void rouletteActTrackUnit(uint32_t u) {
    if (g_rlActCount >= 16 || !validRange(u, 0x44u))
        return;
    for (int32_t i = 0; i < g_rlActCount; ++i) {
        if (g_rlActAddrs[i] == u)
            return;
    }
    if (readU32(u + 0x24u) != 3u)
        return;
    uint16_t rem = readU16(u + 0x32u);
    if (rem >= 1u && rem <= 1000u) {
        g_rlActAddrs[g_rlActCount] = u;
        g_rlActPrev[g_rlActCount]  = rem;
        g_rlActCount++;
        writeU16(u + 0x32u, (uint16_t)(rem + 1u));
    }
}

static uint32_t mashTimerFlagsForHook(uint32_t hookId) {
    if (hookId == HK_MASH_10F720) return K_MASH_TIMER_15BC;
    if (hookId == HK_MASH_1162C0) return K_MASH_TIMER_568 | K_MASH_TIMER_15C0;
    if (hookId == HK_MASH_11FD10) return K_MASH_TIMER_56A;
    return K_MASH_TIMER_568;
}

static void rapidMashPre(RegFrame *f, uint32_t timerFlags) {
    uint32_t pl = f->gpr[4][0];
    int validPl = (pl != 0u && pl == readU32(K_ADDR_PLAYER_PTR) && validRange(pl, 0x1600u));
    int fixOdd  = (validPl && isSixtyFpsActive() && isOddParityTick());
    if (!fixOdd) {
        f->user[0] = 0u;
        return;
    }
    int padPressed = ((readU32(K_ADDR_PAD_EDGE) & 0xF0u) != 0u);
    uint32_t flags = 1u; // bit 0 = active
    if (padPressed) flags |= (1u << 1);

    int32_t prev15b0 = readI32(pl + 0x15B0u);
    if (prev15b0 >= 1 && prev15b0 < 1000) {
        writeI32(pl + 0x15B0u, prev15b0 - 1);
        flags |= (1u << 2); // preDec15b0
    } else if (prev15b0 == 0) {
        flags |= (1u << 3); // preZero15b0
    }

    int32_t prev15b8 = 0;
    if (!padPressed) {
        prev15b8 = readI32(pl + 0x15B8u);
        if (prev15b8 >= 1 && prev15b8 < 1000) {
            writeI32(pl + 0x15B8u, prev15b8 + 1);
            flags |= (1u << 4); // preInc15b8
        }
    }

    uint16_t prev568 = 0u;
    if ((timerFlags & K_MASH_TIMER_568) != 0u) {
        prev568 = readU16(pl + 0x568u);
        if (prev568 >= 1u && prev568 < 1000u) {
            writeU16(pl + 0x568u, (uint16_t)(prev568 + 1u));
            flags |= (1u << 5);
        }
    }

    uint16_t prev56a = 0u;
    if ((timerFlags & K_MASH_TIMER_56A) != 0u) {
        prev56a = readU16(pl + 0x56Au);
        if (prev56a >= 1u && prev56a < 1000u) {
            writeU16(pl + 0x56Au, (uint16_t)(prev56a + 1u));
            flags |= (1u << 6);
        }
    }

    int32_t prev15bc = 0;
    if ((timerFlags & K_MASH_TIMER_15BC) != 0u) {
        prev15bc = readI32(pl + 0x15BCu);
        if (prev15bc >= 1 && prev15bc < 1000) {
            writeI32(pl + 0x15BCu, prev15bc + 1);
            flags |= (1u << 7);
        }
    }

    float prev15c0 = 0.0f;
    if ((timerFlags & K_MASH_TIMER_15C0) != 0u) {
        prev15c0 = readF32(pl + 0x15C0u);
        if (prev15c0 > 0.0f && prev15c0 < 1000.0f) {
            writeF32(pl + 0x15C0u, prev15c0 + K_MASH_PAD_15C0);
            flags |= (1u << 8);
        }
    }

    f->user[0] = flags;
    f->user[1] = pl;
    f->user[2] = (uint32_t)prev15b0;
    f->user[3] = (uint32_t)prev15b8;
    f->user[4] = (uint32_t)prev568;
    f->user[5] = (uint32_t)prev56a;
    f->user[6] = (uint32_t)prev15bc;
    f->user[7] = f2u(prev15c0);
}

static void rapidMashPost(RegFrame *f) {
    uint32_t flags = f->user[0];
    if ((flags & 1u) == 0u)
        return;
    uint32_t pl = f->user[1];
    if (readU32(K_ADDR_PLAYER_PTR) != pl)
        return;

    int padPressed = (flags & (1u << 1)) != 0u;
    int32_t prev15b0 = (int32_t)f->user[2];
    if ((flags & (1u << 2)) != 0u) {
        int32_t cur15b0 = readI32(pl + 0x15B0u);
        if (cur15b0 == prev15b0 - 1 && (prev15b0 >= 2 || !padPressed))
            writeI32(pl + 0x15B0u, prev15b0);
    } else if ((flags & (1u << 3)) != 0u && !padPressed) {
        if (readI32(pl + 0x15B0u) == 1)
            writeI32(pl + 0x15B0u, 0);
    }

    if ((flags & (1u << 4)) != 0u) {
        int32_t prev15b8 = (int32_t)f->user[3];
        if (readI32(pl + 0x15B8u) == prev15b8 + 1)
            writeI32(pl + 0x15B8u, prev15b8);
    }
    if ((flags & (1u << 5)) != 0u) {
        uint16_t prev568 = (uint16_t)f->user[4];
        if (readU16(pl + 0x568u) == (uint16_t)(prev568 + 1u))
            writeU16(pl + 0x568u, prev568);
    }
    if ((flags & (1u << 6)) != 0u) {
        uint16_t prev56a = (uint16_t)f->user[5];
        if (readU16(pl + 0x56Au) == (uint16_t)(prev56a + 1u))
            writeU16(pl + 0x56Au, prev56a);
    }
    if ((flags & (1u << 7)) != 0u) {
        int32_t prev15bc = (int32_t)f->user[6];
        if (readI32(pl + 0x15BCu) == prev15bc + 1)
            writeI32(pl + 0x15BCu, prev15bc);
    }
    if ((flags & (1u << 8)) != 0u) {
        float prev15c0 = u2f(f->user[7]);
        float cur15c0 = readF32(pl + 0x15C0u);
        float cur5a8  = readF32(pl + 0x5A8u);
        float delta   = (prev15c0 + K_MASH_PAD_15C0) - cur15c0;
        if (gh_fabsf(delta) < 0.01f ||
            (cur5a8 > 0.0f && cur5a8 < 10.0f && gh_fabsf(delta - cur5a8) < 0.05f)) {
            writeF32(pl + 0x15C0u, prev15c0);
        }
    }
}

// =============================================================================
// Unified Pre-Hook Dispatcher
// Returns 0 to invoke original function + post-hook, 1 to skip original & return
// =============================================================================
uint32_t gh60_pre_hook(uint32_t hookId, RegFrame *f) {
    if (hookId >= HK_MASH_10F720 && hookId <= HK_MASH_11FD10) {
        rapidMashPre(f, mashTimerFlagsForHook(hookId));
        return 0u;
    }

    switch (hookId) {
    case HK_GAME_LOOP: {
        gh60_header.parity_tick++;
        gh60_header.gameloop_count++;
        g_rlActCount = 0;
        if (isSixtyFpsActive() && isOddParityTick()) {
            for (uint32_t i = 0u; i < 8u; ++i)
                rouletteActTrackUnit(K_ADDR_ACTION_BTN_MGR + 0x104u + i * 0x44u);
            uint32_t node = readU32(K_ADDR_ACTION_BTN_MGR + 0xF8u);
            for (int32_t guard = 0; guard < 16 && validRange(node, 0x44u); ++guard) {
                rouletteActTrackUnit(node);
                uint32_t next = readU32(node + 0x04u);
                if (next == 0u || next == node)
                    break;
                node = next;
            }
        }
        return 0u;
    }

    case HK_EM_MANAGE_MAIN: {
        uint32_t emMgr = f->gpr[4][0];
        f->user[0] = emMgr;
        if (validRange(emMgr, 0x550u))
            refreshActiveEnemies(emMgr);
        return 0u;
    }

    case HK_SET_MOTION_INFO: {
        f->user[0] = f->gpr[4][0];
        return 0u;
    }

    case HK_SET_MOTION_STEP: {
        f->user[0] = f->gpr[4][0];   // obj
        f->user[1] = f->gpr[31][0];  // caller $ra
        f->user[2] = f2u(f->fpr[12]); // stepArg ($f12)
        return 0u;
    }

    case HK_MOVE_MOTION:
    case HK_MOTION_SEQ_CTR: {
        uint32_t obj = f->gpr[4][0];
        uint32_t plPtr = readU32(K_ADDR_PLAYER_PTR);
        int isGene = (plPtr != 0u && obj == plPtr);
        uint32_t minLen = (hookId == HK_MOVE_MOTION) ? 0x5B0u : 0x450u;
        int validObj = validRange(obj, minLen);
        float stepVal = validObj ? readF32(obj + 0x444u) : 0.0f;
        int compEnemy = validObj && shouldCompensateEnemyMotion(obj, isGene, stepVal);
        f->user[0] = (uint32_t)compEnemy;
        if (compEnemy) {
            float compStep = stepVal * 2.0f;
            f->user[1] = obj;
            f->user[2] = g_enemyCompObj;
            f->user[3] = f2u(stepVal);
            f->user[4] = f2u(compStep);
            writeF32(obj + 0x444u, compStep);
            g_enemyCompObj = obj;
            gh60_header.motion_comp_count++;
        }
        return 0u;
    }

    case HK_SET_HIT_STOP: {
        int32_t val = (int32_t)f->gpr[5][0];
        if (isSixtyFpsActive() && val > 0 && val < 120) {
            int32_t doubled = val * 2;
            f->gpr[5][0] = (uint32_t)doubled;
            f->gpr[5][1] = 0u; // positive int32 -> 64-bit sign extension is 0
        }
        return GH60_ACT_TAIL;
    }

    case HK_MOVE_EFFECT: {
        int scaleEff = isSixtyFpsActive();
        f->user[0] = (uint32_t)scaleEff;
        if (scaleEff) {
            uint32_t savedFlags = readU32(K_ADDR_GAME_FLAGS);
            float curRate = readF32(K_ADDR_EFFECT_RATE);
            float scaledRate = (curRate > 0.001f && curRate < 10.0f) ? (curRate * 0.5f) : 0.5f;
            f->user[1] = savedFlags;
            writeU32(K_ADDR_GAME_FLAGS, savedFlags | 0x00020000u);
            writeF32(K_ADDR_EFFECT_RATE, scaledRate);
        }
        return 0u;
    }

    case HK_ESP_WOBBLE: {
        uint32_t obj = f->gpr[4][0];
        int scale = isSixtyFpsActive() && validRange(obj, 0x2E4u);
        f->user[0] = (uint32_t)scale;
        if (scale) {
            float s2c8 = readF32(obj + 0x2C8u);
            float s2cc = readF32(obj + 0x2CCu);
            float s2dc = readF32(obj + 0x2DCu);
            f->user[1] = obj;
            f->user[2] = f2u(s2c8);
            f->user[3] = f2u(s2cc);
            f->user[4] = f2u(s2dc);
            writeF32(obj + 0x2C8u, s2c8 * 0.5f);
            writeF32(obj + 0x2CCu, s2cc * 0.5f);
            writeF32(obj + 0x2DCu, s2dc * 0.5f);
        }
        return 0u;
    }

    case HK_TIMED_BUTTON_TICK:
    case HK_ACTION_BUTTON_CHECK: {
        uint32_t unit = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(unit, 0x38u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = unit;
            f->user[2] = (uint32_t)readU16(unit + 0x32u);
        }
        return 0u;
    }

    case HK_CLASS_FADE: {
        uint32_t obj = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(obj, 0x20u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = obj;
            f->user[2] = (uint32_t)readU16(obj + 0x1Au);
        }
        return 0u;
    }

    case HK_FADE_OVERLAY: {
        uint32_t obj = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(obj, 0xEE0u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = obj;
            f->user[2] = (uint32_t)readU8(obj + 0xED4u);
            f->user[3] = readU32(obj + 0xED8u);
        }
        return 0u;
    }

    case HK_ROULETTE_UPDATE: {
        uint32_t obj = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(obj, 0x4D4u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = obj;
            f->user[2] = (uint32_t)readU16(obj + 0x41Eu);
            f->user[3] = (uint32_t)readU16(obj + 0x420u);
            f->user[4] = (uint32_t)readU16(obj + 0x4D0u);
            f->user[5] = readU32(obj + 0x364u);
            f->user[6] = readU32(obj + 0x368u);
            f->user[7] = f2u(readF32(obj + 0x2A4u));
            f->user[8] = f2u(readF32(obj + 0x338u));
        }
        return 0u;
    }

    case HK_ROULETTE_SPIN1:
    case HK_ROULETTE_SPIN2: {
        uint32_t obj = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(obj, 0x340u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = obj;
            f->user[2] = f2u(readF32(obj + 0x2A4u));
            f->user[3] = f2u(readF32(obj + 0x338u));
        }
        return 0u;
    }

    case HK_PLAYER_ROULETTE_STATE: {
        uint32_t pl = f->gpr[4][0];
        int validPl = (pl != 0u && pl == readU32(K_ADDR_PLAYER_PTR) && validRange(pl, 0x1680u));
        int fixOdd  = (validPl && isSixtyFpsActive() && isOddParityTick() && (readU8(pl + 0x2F6u) == 1u));
        if (!fixOdd) {
            f->user[0] = 0u;
            return 0u;
        }
        uint32_t flags = 1u;
        int32_t prev15b0 = readI32(pl + 0x15B0u);
        if (prev15b0 >= 1 && prev15b0 <= 1000) {
            writeI32(pl + 0x15B0u, prev15b0 + 1);
            flags |= (1u << 1);
        }
        uint16_t prev568 = readU16(pl + 0x568u);
        if (prev568 >= 1u && prev568 <= 100u) {
            writeU16(pl + 0x568u, (uint16_t)(prev568 + 1u));
            flags |= (1u << 2);
        }
        f->user[0] = flags;
        f->user[1] = pl;
        f->user[2] = (uint32_t)prev15b0;
        f->user[3] = (uint32_t)prev568;
        return 0u;
    }

    case HK_ENEMY_HIT_STUN: {
        uint32_t obj = f->gpr[4][0];
        int active60 = isSixtyFpsActive() && validRange(obj, 0x614u);
        f->user[0] = (uint32_t)active60;
        if (active60) {
            f->user[1] = obj;
            f->user[2] = (uint32_t)readU8(obj + 0x2F5u);
        }
        return 0u;
    }

    case HK_SLOT_COOLDOWN: {
        uint32_t obj = f->gpr[4][0];
        int fixOdd = isSixtyFpsActive() && isOddParityTick() && validRange(obj, 0x1660u);
        f->user[0] = (uint32_t)fixOdd;
        if (fixOdd) {
            f->user[1] = obj;
            f->user[2] = readU32(obj + 0x1658u);
        }
        return 0u;
    }

    case HK_START_STUN: {
        uint32_t obj = f->gpr[4][0];
        int active60 = isSixtyFpsActive() && validRange(obj, 0x970u);
        f->user[0] = (uint32_t)active60;
        if (active60) {
            f->user[1] = obj;
            f->user[2] = f2u(readF32(obj + 0x964u));
        }
        return 0u;
    }

    case HK_CAMERA_VIB: {
        if (isSixtyFpsActive() && isOddParityTick())
            return GH60_ACT_SKIP; // skip orig_cameraVib completely!
        return GH60_ACT_TAIL;
    }

    case HK_ENEMY_BACK_JUMP: {
        uint32_t obj = f->gpr[4][0];
        int active60 = isSixtyFpsActive() && validRange(obj, 0x600u);
        uint8_t st2f6 = active60 ? readU8(obj + 0x2F6u) : 0u;
        int scaleAir  = active60 && (st2f6 == 1u);
        int holdRecov = active60 && (st2f6 == 3u) && isOddParityTick();
        f->user[0] = (scaleAir ? 1u : (holdRecov ? 2u : 0u));
        f->user[1] = obj;
        if (scaleAir) {
            float vy = readF32(obj + 0x5C4u);
            f->user[2] = f2u(vy);
            writeF32(obj + 0x5C4u, vy * 0.5f);
        } else if (holdRecov) {
            f->user[2] = readU32(obj + 0x5F0u);
        }
        return 0u;
    }

    case HK_ENEMY_ST11: {
        uint32_t obj = f->gpr[4][0];
        int active60 = isSixtyFpsActive() && validRange(obj, 0x600u);
        f->user[0] = (uint32_t)active60;
        if (active60) {
            f->user[1] = obj;
            f->user[2] = (uint32_t)readU8(obj + 0x2F6u);
        }
        return 0u;
    }

    case HK_SCENARIO_MOVE: {
        g_scenarioMoveDepth++;
        return 0u;
    }

    case HK_TASK_WORK_STEP: {
        if (g_scenarioMoveDepth > 0 && isSixtyFpsActive() && isOddParityTick()) {
            uint32_t task = f->gpr[4][0];
            if (validRange(task, 0x10u) && readU16(task + 0x0Cu) == 1u) {
                uint16_t rem = readU16(task + 0x0Eu);
                if (rem >= 1u && rem < 0xFFFFu)
                    writeU16(task + 0x0Eu, (uint16_t)(rem + 1u));
            }
        }
        // Pure pre-hook: release pool slot and tail-jump into orig_taskWorkStep
        // BEFORE it calls WakeupThread/WaitSema to switch EE coroutine threads!
        return GH60_ACT_TAIL;
    }

    case HK_SCENARIO_IS_CAM_END: {
        // Complete replacement for 13-instruction cScenario_isCamEnd (0x002C4040)
        // plus 60 FPS CAM_WAIT_UNBLOCK fix. Returns skip_orig = 1.
        uint32_t scen = f->gpr[4][0];
        uint32_t ret = 1u;
        if (validRange(scen, 0x112u)) {
            if (readU8(scen + 0x111u) != 0u) {
                uint32_t camEnd = readU32(K_ADDR_MOTCAM_END_FLAG);
                if ((camEnd & 2u) != 0u) {
                    writeU8(scen + 0x111u, 0u);
                    ret = 1u;
                } else {
                    ret = 0u;
                    if (isSixtyFpsActive() && camEnd == 0u) {
                        uint32_t activeCamClass = readU32(K_ADDR_ACTIVE_CAM_CLASS);
                        if (activeCamClass != 0u && (activeCamClass & 0x4u) == 0u) {
                            writeU8(scen + 0x111u, 0u);
                            ret = 1u;
                            gh60_header.cam_unblock_count++;
                        }
                    }
                }
            }
        }
        f->gpr[2][0] = ret;
        f->gpr[2][1] = 0u;
        return 1u;
    }

    default:
        return 0u;
    }
}

// =============================================================================
// Unified Post-Hook Dispatcher
// =============================================================================
void gh60_post_hook(uint32_t hookId, RegFrame *f) {
    if (hookId >= HK_MASH_10F720 && hookId <= HK_MASH_11FD10) {
        rapidMashPost(f);
        return;
    }

    switch (hookId) {
    case HK_GAME_LOOP: {
        for (int32_t i = 0; i < g_rlActCount; ++i) {
            if (readU16(g_rlActAddrs[i] + 0x32u) == (uint16_t)(g_rlActPrev[i] + 1u))
                writeU16(g_rlActAddrs[i] + 0x32u, g_rlActPrev[i]);
        }
        g_rlActCount = 0;
        // Immediately reflect any cutscene start/end flag toggled during gameLoop
        // before main() checks 0x00747A09 for VBlank pacing!
        gh60_update_divider();
        return;
    }

    case HK_EM_MANAGE_MAIN: {
        uint32_t emMgr = f->user[0];
        if (validRange(emMgr, 0x550u))
            refreshActiveEnemies(emMgr);
        return;
    }

    case HK_SET_MOTION_INFO: {
        uint32_t obj = f->user[0];
        if (*(volatile uint8_t *)K_ADDR_FRAME_DIVIDER == 1u && validRange(obj, 0x450u)) {
            float bldCur = readF32(obj + 0x438u);
            float bldMax = readF32(obj + 0x43Cu);
            if (bldMax > 0.01f && bldMax < 120.0f && bldCur > 0.01f && bldCur <= bldMax + 0.01f) {
                writeF32(obj + 0x438u, bldCur * 0.5f);
                writeF32(obj + 0x43Cu, bldMax * 0.5f);
            }
        }
        return;
    }

    case HK_SET_MOTION_STEP: {
        uint32_t obj = f->user[0];
        uint32_t ra  = f->user[1];
        float stepArg = u2f(f->user[2]);
        if (obj != 0u) {
            uint32_t plPtr = readU32(K_ADDR_PLAYER_PTR);
            int isGene = (plPtr != 0u && obj == plPtr);
            int isEmMgrCaller = (!isGene && isEmMgrHalvedSetStepRa(ra));
            if (isGene || ra == 0x00290590u || isActiveEnemy(obj)) {
                ActorStepTrack *a = findOrAllocActor(obj);
                if (a != (ActorStepTrack *)0) {
                    a->setStepRa = ra;
                    if (!isGene) {
                        if (isEmMgrCaller && gh_fabsf(stepArg) <= 0.55f && isSixtyFpsActive()) {
                            a->stepWasHalvedByEmMgr = 1u;
                            a->emMgrStepVal = stepArg;
                        } else {
                            a->stepWasHalvedByEmMgr = 0u;
                            a->emMgrStepVal = 0.0f;
                        }
                    }
                }
            }
        }
        return;
    }

    case HK_MOVE_MOTION:
    case HK_MOTION_SEQ_CTR: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            g_enemyCompObj = f->user[2];
            float stepVal  = u2f(f->user[3]);
            float compStep = u2f(f->user[4]);
            if (readF32(obj + 0x444u) == compStep)
                writeF32(obj + 0x444u, stepVal);
        }
        return;
    }

    case HK_MOVE_EFFECT: {
        if (f->user[0] != 0u)
            writeU32(K_ADDR_GAME_FLAGS, f->user[1]);
        return;
    }

    case HK_ESP_WOBBLE: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            writeF32(obj + 0x2C8u, u2f(f->user[2]));
            writeF32(obj + 0x2CCu, u2f(f->user[3]));
            writeF32(obj + 0x2DCu, u2f(f->user[4]));
        }
        return;
    }

    case HK_TIMED_BUTTON_TICK:
    case HK_ACTION_BUTTON_CHECK: {
        if (f->user[0] != 0u) {
            uint32_t unit = f->user[1];
            uint16_t prev32 = (uint16_t)f->user[2];
            if (prev32 > 0u && readU16(unit + 0x32u) == (uint16_t)(prev32 - 1u))
                writeU16(unit + 0x32u, prev32);
        }
        return;
    }

    case HK_CLASS_FADE: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            uint16_t prev1a = (uint16_t)f->user[2];
            if (readU16(obj + 0x1Au) == (uint16_t)(prev1a + 1u))
                writeU16(obj + 0x1Au, prev1a);
        }
        return;
    }

    case HK_FADE_OVERLAY: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            uint8_t prevEd4 = (uint8_t)f->user[2];
            uint32_t prevEd8 = f->user[3];
            if (readU8(obj + 0xED4u) == prevEd4 && readU32(obj + 0xED8u) == prevEd8 + 1u)
                writeU32(obj + 0xED8u, prevEd8);
        }
        return;
    }

    case HK_ROULETTE_UPDATE: {
        if (f->user[0] != 0u) {
            uint32_t obj    = f->user[1];
            uint16_t prev41e = (uint16_t)f->user[2];
            uint16_t prev420 = (uint16_t)f->user[3];
            uint16_t prev4d0 = (uint16_t)f->user[4];
            uint32_t prev364 = f->user[5];
            uint32_t prev368 = f->user[6];
            float prev2a4 = u2f(f->user[7]);
            float prev338 = u2f(f->user[8]);

            if (prev4d0 > 0u && readU16(obj + 0x4D0u) == (uint16_t)(prev4d0 - 1u))
                writeU16(obj + 0x4D0u, prev4d0);
            float cur2a4 = readF32(obj + 0x2A4u);
            float cur338 = readF32(obj + 0x338u);
            if (prev2a4 > 0.0f && cur2a4 > 0.0f && cur2a4 < prev2a4)
                writeF32(obj + 0x2A4u, prev2a4);
            if (prev338 > 0.0f && cur338 > 0.0f && cur338 < prev338)
                writeF32(obj + 0x338u, prev338);
            if (prev41e == 3u && readU16(obj + 0x41Eu) == 3u &&
                readU16(obj + 0x420u) == prev420) {
                if (readU32(obj + 0x364u) == (prev364 + 0xE0000000u))
                    writeU32(obj + 0x364u, prev364);
                if (readU32(obj + 0x368u) == (prev368 + 0xF0000000u))
                    writeU32(obj + 0x368u, prev368);
            }
        }
        return;
    }

    case HK_ROULETTE_SPIN1:
    case HK_ROULETTE_SPIN2: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            float prev2a4 = u2f(f->user[2]);
            float prev338 = u2f(f->user[3]);
            float cur2a4 = readF32(obj + 0x2A4u);
            float cur338 = readF32(obj + 0x338u);
            if (prev2a4 > 0.0f && cur2a4 > 0.0f && cur2a4 < prev2a4)
                writeF32(obj + 0x2A4u, prev2a4);
            if (prev338 > 0.0f && cur338 > 0.0f && cur338 < prev338)
                writeF32(obj + 0x338u, prev338);
        }
        return;
    }

    case HK_PLAYER_ROULETTE_STATE: {
        uint32_t flags = f->user[0];
        if ((flags & 1u) == 0u)
            return;
        uint32_t pl = f->user[1];
        if (readU32(K_ADDR_PLAYER_PTR) != pl)
            return;
        if ((flags & (1u << 1)) != 0u) {
            int32_t prev15b0 = (int32_t)f->user[2];
            if (readI32(pl + 0x15B0u) == prev15b0 + 1)
                writeI32(pl + 0x15B0u, prev15b0);
        }
        if ((flags & (1u << 2)) != 0u) {
            uint16_t prev568 = (uint16_t)f->user[3];
            if (readU16(pl + 0x568u) == (uint16_t)(prev568 + 1u))
                writeU16(pl + 0x568u, prev568);
        }
        return;
    }

    case HK_ENEMY_HIT_STUN: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            uint8_t prev2f5 = (uint8_t)f->user[2];
            if (prev2f5 == 0u && readU8(obj + 0x2F5u) == 1u && readU16(obj + 0x60Eu) == 2u)
                writeU16(obj + 0x60Eu, 5u);
        }
        return;
    }

    case HK_SLOT_COOLDOWN: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            uint32_t prev1658 = f->user[2];
            if (prev1658 > 1u && readU32(obj + 0x1658u) == prev1658 - 1u)
                writeU32(obj + 0x1658u, prev1658);
        }
        return;
    }

    case HK_START_STUN: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            float prev964 = u2f(f->user[2]);
            if (readU16(obj + 0x644u) == 4u)
                writeU16(obj + 0x644u, 8u);
            float cur964 = readF32(obj + 0x964u);
            if (cur964 > prev964 && (cur964 - prev964) < 0.2f)
                writeF32(obj + 0x964u, prev964 + (cur964 - prev964) * 0.5f);
        }
        return;
    }

    case HK_ENEMY_BACK_JUMP: {
        uint32_t mode = f->user[0];
        uint32_t obj  = f->user[1];
        if (mode == 1u && readU8(obj + 0x2F6u) == 1u) {
            float vyAfter = readF32(obj + 0x5C4u);
            if (vyAfter != 0.0f) {
                float vyBefore = u2f(f->user[2]);
                writeF32(obj + 0x5C4u, vyBefore - 0.013f);
            }
        } else if (mode == 2u) {
            uint32_t t5f0Before = f->user[2];
            if (t5f0Before > 0u && t5f0Before < 60u &&
                readU8(obj + 0x2F6u) == 3u &&
                readU32(obj + 0x5F0u) == t5f0Before - 1u) {
                writeU32(obj + 0x5F0u, t5f0Before);
            }
        }
        return;
    }

    case HK_ENEMY_ST11: {
        if (f->user[0] != 0u) {
            uint32_t obj = f->user[1];
            uint8_t st2f6Before = (uint8_t)f->user[2];
            if (st2f6Before == 1u &&
                readU8(obj + 0x2F4u) == 1u &&
                readU8(obj + 0x2F5u) == 11u &&
                readU8(obj + 0x2F6u) == 1u) {
                float spd = readF32(obj + 0x5A8u);
                if (spd >= 0.45f && spd < 1.0f) {
                    if (readU8(obj + 0x2F7u) != 0u) {
                        writeU8(obj + 0x2F4u, 1u);
                        writeU8(obj + 0x2F5u, 4u);
                        writeU8(obj + 0x2F6u, 0u);
                        writeU8(obj + 0x2F7u, 2u);
                    } else {
                        writeU8(obj + 0x2F6u, 2u);
                    }
                }
            }
        }
        return;
    }

    case HK_SCENARIO_MOVE: {
        g_scenarioMoveDepth--;
        return;
    }

    default:
        return;
    }
}
