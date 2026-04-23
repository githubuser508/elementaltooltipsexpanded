/*
 * ElementalTooltipsExpanded.c - Expand element icon rendering
 *
 * Hooks the icon assembly function so that ALL element bitmask bits
 * are checked for icon rendering, not just the 11 hardcoded in vanilla.
 * Fails silently if the SWF frame label doesn't exist.
 *
 * Uses Mewjector v3 API for hook chaining.
 *
 * Multi-instance behavior:
 *   If two copies of this DLL both get loaded, the first copy to arrive
 *   claims the "ElementalTooltipsExpanded/active" role in Mewjector's
 *   name table. Every subsequent copy detects the collision, emits one
 *   diagnostic line via OutputDebugStringA plus Mewjector's shared log,
 *   and stays completely inert -- no hooks, no log file, no writes.
 *
 * Build: run build.bat
 */

#include "ElementalTooltipsExpanded.h"
#include "mewjector.h"
#include <stdarg.h>

#define MOD_NAME "ElementalTooltipsExpanded"


/* ===================================================================
 *  Element frame label lookup table
 *
 *  Index = enum value (0-37).  NULL = skip (no icon for this value).
 *  Enum values 28 and 34 are gaps in the original enum.
 * =================================================================== */

const char* g_elemFrameLabels[] = {
    /* 0  None              */  NULL,
    /* 1  Electric           */  "ELECTRIC",
    /* 2  Fire               */  "FIRE",
    /* 3  Water              */  "WATER",
    /* 4  Grass              */  "GRASS",
    /* 5  Ice                */  "ICE",
    /* 6  Earth              */  "EARTH",
    /* 7  Wind               */  "WIND",
    /* 8  Holy               */  "HOLY",
    /* 9  Rock               */  "ROCK",
    /* 10 Metal              */  "METAL",
    /* 11 Poison             */  "POISON",
    /* 12 Dust               */  "DUST",
    /* 13 Shadow             */  "SHADOW",
    /* 14 Blood              */  "BLOOD",
    /* 15 Mutate             */  "MUTATE",
    /* 16 Explosion          */  "EXPLOSION",
    /* 17 Gravity            */  "GRAVITY",
    /* 18 Conducted          */  "CONDUCTED",
    /* 19 Heavy              */  "HEAVY",
    /* 20 Immobile           */  "IMMOBILE",
    /* 21 Stunned            */  "STUNNED",
    /* 22 Napalm             */  "NAPALM",
    /* 23 Bloom              */  "BLOOM",
    /* 24 Slide_forever      */  "SLIDEFOREVER",
    /* 25 Dont_break_tentacles */ "DONT_BREAK_TENTACLES",
    /* 26 Break_web          */  "BREAK_WEB",
    /* 27 Swimming           */  "SWIMMING",
    /* 28 (gap)              */  NULL,
    /* 29 Creep              */  "CREEP",
    /* 30 Quake              */  "QUAKE",
    /* 31 Freeze_pierce      */  "FREEZE_PIERCE",
    /* 32 Spikes             */  "SPIKES",
    /* 33 Heat               */  "HEAT",
    /* 34 (gap)              */  NULL,
    /* 35 Very_hot           */  "VERY_HOT",
    /* 36 Greater_water      */  "GREATER_WATER",
    /* 37 Lesser_water       */  "LESSER_WATER",
};

#define ELEM_TABLE_SIZE (sizeof(g_elemFrameLabels) / sizeof(g_elemFrameLabels[0]))


/* ===================================================================
 *  Globals
 * =================================================================== */

static MewjectorAPI mj;
static UINT_PTR     g_gameBase = 0;

/* Multi-instance coordination */
static HMODULE g_hSelf            = NULL;
static char    g_instanceToken[32] = {0};
static int     g_isActive         = 0;

/* Trampoline to the next hook / original function */
static fn_icon_assembly g_origIconAssembly = NULL;

/* Game function pointers */
static fn_goto_and_stop   g_gotoAndStop   = NULL;
static fn_find_child_name g_findChildName = NULL;
static fn_sso_build       g_ssoBuild      = NULL;
static fn_sso_free        g_ssoFree       = NULL;

/* Logging */
static FILE*            g_logFile = NULL;
static CRITICAL_SECTION g_logCS;


/* ===================================================================
 *  Logging
 * =================================================================== */

void ETLog(const char* fmt, ...)
{
    va_list ap;
    if (!g_logFile) return;
    EnterCriticalSection(&g_logCS);
    va_start(ap, fmt);
    vfprintf(g_logFile, fmt, ap);
    va_end(ap);
    fprintf(g_logFile, "\n");
    fflush(g_logFile);
    LeaveCriticalSection(&g_logCS);
}


/* ===================================================================
 *  SSO helper: build a temporary SSO string, use it, free it
 * =================================================================== */

static inline void* FindChildByStr(void* parent, const char* name)
{
    unsigned char sso[32];
    void* result;
    ETLog("    FindChildByStr(\"%s\")", name);
    g_ssoBuild(sso, name);
    /* NOTE: g_findChildName (2-arg wrapper at RVA 0x59df0) internally
     * frees the SSO it receives. Do NOT call g_ssoFree afterward. */
    result = g_findChildName(parent, sso);
    ETLog("      -> 0x%llX", (unsigned long long)(UINT_PTR)result);
    return result;
}

static inline void GotoFrameLabel(void* movieclip, const char* label)
{
    unsigned char sso[32];
    ETLog("    GotoFrameLabel(\"%s\")", label);
    g_ssoBuild(sso, label);
    g_gotoAndStop(movieclip, sso);
    /* gotoAndStop does NOT free the label SSO, so we must free it */
    g_ssoFree(sso);
}


/* ===================================================================
 *  Vanilla element bitmask: the 11 elements the original handles.
 *  We count how many of these are active to know which slots (0-2)
 *  are already taken, then fill remaining slots with non-vanilla
 *  elements.
 * =================================================================== */

#define VANILLA_ELEM_MASK ( \
    (1ULL <<  1) | /* Electric  */ \
    (1ULL <<  2) | /* Fire      */ \
    (1ULL <<  3) | /* Water     */ \
    (1ULL <<  4) | /* Grass     */ \
    (1ULL <<  5) | /* Ice       */ \
    (1ULL <<  6) | /* Earth     */ \
    (1ULL <<  7) | /* Wind      */ \
    (1ULL <<  8) | /* Holy      */ \
    (1ULL << 13) | /* Shadow    */ \
    (1ULL << 16) | /* Explosion */ \
    (1ULL << 17)   /* Gravity   */ \
)


/* ===================================================================
 *  Element icon override: post-processing after original function
 *
 *  The original handles 11 vanilla elements + musical. We count how
 *  many vanilla slots it filled, then continue filling remaining
 *  slots with any non-vanilla elements that are set.
 * =================================================================== */

static void OverrideElementIcons(void* ability, void* movieclip)
{
    unsigned long long elemA, elemB, elemC, elemFlags;
    unsigned long long vanillaHits, nonVanillaFlags;
    int vanillaSlotCount, slot;
    unsigned int bit;
    void* elemChild;

    ETLog("OverrideElementIcons(ability=0x%llX, movieclip=0x%llX)",
          (unsigned long long)(UINT_PTR)ability,
          (unsigned long long)(UINT_PTR)movieclip);

    if (!ability || !movieclip) {
        ETLog("  BAIL: null pointer (ability=%p, movieclip=%p)", ability, movieclip);
        return;
    }

    /* Read the element bitmask - each field is 32-bit in the struct,
     * but we widen to 64-bit for safe shifting on bits 32+ */
    elemA = (unsigned long long)*(unsigned int*)((UINT_PTR)ability + ABIL_ELEM_A);
    elemB = (unsigned long long)*(unsigned int*)((UINT_PTR)ability + ABIL_ELEM_B);
    elemC = (unsigned long long)*(unsigned int*)((UINT_PTR)ability + ABIL_ELEM_C);
    elemFlags = elemA | elemB | elemC;
    ETLog("  flags=0x%llX (A=0x%llX B=0x%llX C=0x%llX)",
          elemFlags, elemA, elemB, elemC);

    /* Figure out how many slots the vanilla code already filled.
     * Vanilla processes elements in the same bit order we do (low to high),
     * capped at 3 slots. Count how many vanilla bits are set. */
    vanillaHits = elemFlags & VANILLA_ELEM_MASK;
    vanillaSlotCount = 0;
    {
        unsigned long long tmp = vanillaHits;
        while (tmp) {
            vanillaSlotCount++;
            tmp &= (tmp - 1); /* clear lowest set bit */
        }
        if (vanillaSlotCount > MAX_ELEM_SLOTS)
            vanillaSlotCount = MAX_ELEM_SLOTS;
    }

    /* Non-vanilla elements: bits set in elemFlags but NOT in VANILLA_ELEM_MASK */
    nonVanillaFlags = elemFlags & ~VANILLA_ELEM_MASK;

    ETLog("  vanillaHits=0x%llX (%d slots used), nonVanilla=0x%llX",
          vanillaHits, vanillaSlotCount, nonVanillaFlags);

    /* If no non-vanilla elements, nothing for us to do */
    if (nonVanillaFlags == 0) {
        ETLog("  No non-vanilla elements, skipping override");
        return;
    }

    /* If vanilla already filled all 3 slots, we can't add more */
    if (vanillaSlotCount >= MAX_ELEM_SLOTS) {
        ETLog("  All 3 slots used by vanilla elements, can't add more");
        return;
    }

    /* Fill remaining slots with non-vanilla elements */
    slot = vanillaSlotCount;
    for (bit = 1; bit <= ELEM_MAX_BIT && slot < MAX_ELEM_SLOTS; bit++) {
        unsigned long long mask = (1ULL << bit);

        /* Skip vanilla elements (already handled) */
        if (mask & VANILLA_ELEM_MASK) continue;

        if (!(nonVanillaFlags & mask)) continue;
        if (bit >= ELEM_TABLE_SIZE || !g_elemFrameLabels[bit]) continue;

        /* Get the elementN child and set its frame label.
         * Vanilla handles positioning via SWF layout - no explicit
         * position call needed. Just gotoAndStop to the right frame. */
        {
            char slotName[16];
            slotName[0] = 'e'; slotName[1] = 'l'; slotName[2] = 'e';
            slotName[3] = 'm'; slotName[4] = 'e'; slotName[5] = 'n';
            slotName[6] = 't'; slotName[7] = '0' + (char)slot;
            slotName[8] = '\0';

            elemChild = FindChildByStr(movieclip, slotName);
            if (elemChild) {
                GotoFrameLabel(elemChild, g_elemFrameLabels[bit]);
                ETLog("  Slot %d -> %s (bit %u)", slot, g_elemFrameLabels[bit], bit);
            } else {
                ETLog("  Slot %d: child \"%s\" not found", slot, slotName);
            }
        }
        slot++;
    }

    ETLog("  Element bit scan done, %d non-vanilla slots filled (total %d)",
          slot - vanillaSlotCount, slot);

    /* Musical tag handling removed - vanilla already does this. */

    if (slot > vanillaSlotCount) {
        ETLog("  Total element icons placed: %d vanilla + %d new (flags=0x%016llX)",
              vanillaSlotCount, slot - vanillaSlotCount, (unsigned long long)elemFlags);
    }
}


/* ===================================================================
 *  Hook: Icon assembly function
 *
 *  Calls the original, then overrides element icon rendering.
 * =================================================================== */

static void __fastcall HookIconAssembly(void* ability, void* movieclip, int variant)
{
    ETLog("=== HookIconAssembly(ability=0x%llX, mc=0x%llX, variant=%d) ===",
          (unsigned long long)(UINT_PTR)ability,
          (unsigned long long)(UINT_PTR)movieclip,
          variant);

    /* Let the original do all its work (shell, type, damage, mana, etc.) */
    ETLog("  Calling original...");
    g_origIconAssembly(ability, movieclip, variant);
    ETLog("  Original returned OK");

    /* Now override just the element icon portion */
    OverrideElementIcons(ability, movieclip);
    ETLog("=== HookIconAssembly complete ===");
}


/* ===================================================================
 *  Crash diagnostic handler (minimal)
 * =================================================================== */

static const char* IdentifyAddress(UINT_PTR addr)
{
    /* Check if address is in one of our functions */
    if (addr >= (UINT_PTR)HookIconAssembly &&
        addr <  (UINT_PTR)HookIconAssembly + 0x1000)
        return "HookIconAssembly";
    if (addr >= (UINT_PTR)OverrideElementIcons &&
        addr <  (UINT_PTR)OverrideElementIcons + 0x2000)
        return "OverrideElementIcons";
    if (addr >= (UINT_PTR)FindChildByStr &&
        addr <  (UINT_PTR)FindChildByStr + 0x200)
        return "FindChildByStr";
    if (addr >= (UINT_PTR)GotoFrameLabel &&
        addr <  (UINT_PTR)GotoFrameLabel + 0x200)
        return "GotoFrameLabel";

    /* Check if address is in a known game function */
    if (g_gameBase) {
        UINT_PTR rva = addr - g_gameBase;
        if (rva >= RVA_GOTO_AND_STOP && rva < RVA_GOTO_AND_STOP + 0x1000)
            return "game:gotoAndStop";
        if (rva >= RVA_FIND_CHILD_NAME && rva < RVA_FIND_CHILD_NAME + 0x500)
            return "game:findChildName";
        if (rva >= RVA_SSO_BUILD && rva < RVA_SSO_BUILD + 0x200)
            return "game:ssoBuild";
        if (rva >= RVA_SSO_FREE && rva < RVA_SSO_FREE + 0x200)
            return "game:ssoFree";
        if (rva >= RVA_ICON_ASSEMBLY && rva < RVA_ICON_ASSEMBLY + 0x2000)
            return "game:iconAssembly(original)";
    }
    return NULL;
}

static LONG WINAPI CrashHandler(EXCEPTION_POINTERS* ep)
{
    CONTEXT* ctx = ep->ContextRecord;
    UINT_PTR rip = (UINT_PTR)ctx->Rip;
    UINT_PTR rsp = (UINT_PTR)ctx->Rsp;
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    const char* loc;
    int i;

    /* Always log - we want to catch crashes in game functions we called */
    ETLog("** EXCEPTION 0x%08lX at RIP=0x%016llX **",
          (unsigned long)code, (unsigned long long)rip);

    if (g_gameBase) {
        ETLog("  RVA from game base: 0x%llX",
              (unsigned long long)(rip - g_gameBase));
    }

    loc = IdentifyAddress(rip);
    if (loc) {
        ETLog("  Location: %s", loc);
    }

    /* Full register dump */
    ETLog("  RAX=0x%016llX  RBX=0x%016llX  RCX=0x%016llX  RDX=0x%016llX",
          (unsigned long long)ctx->Rax, (unsigned long long)ctx->Rbx,
          (unsigned long long)ctx->Rcx, (unsigned long long)ctx->Rdx);
    ETLog("  RSI=0x%016llX  RDI=0x%016llX  RBP=0x%016llX  RSP=0x%016llX",
          (unsigned long long)ctx->Rsi, (unsigned long long)ctx->Rdi,
          (unsigned long long)ctx->Rbp, (unsigned long long)rsp);
    ETLog("  R8 =0x%016llX  R9 =0x%016llX  R10=0x%016llX  R11=0x%016llX",
          (unsigned long long)ctx->R8,  (unsigned long long)ctx->R9,
          (unsigned long long)ctx->R10, (unsigned long long)ctx->R11);
    ETLog("  R12=0x%016llX  R13=0x%016llX  R14=0x%016llX  R15=0x%016llX",
          (unsigned long long)ctx->R12, (unsigned long long)ctx->R13,
          (unsigned long long)ctx->R14, (unsigned long long)ctx->R15);

    /* Stack trace - dump return addresses from stack */
    ETLog("  Stack (top 16 QWORDs from RSP):");
    for (i = 0; i < 16; i++) {
        UINT_PTR* stackPtr = (UINT_PTR*)(rsp + i * 8);
        UINT_PTR val;
        const char* stackLoc;

        /* Guard against bad stack pointer */
        __try {
            val = *stackPtr;
        } __except(EXCEPTION_EXECUTE_HANDLER) {
            ETLog("    [RSP+0x%02X] = <unreadable>", i * 8);
            continue;
        }

        stackLoc = IdentifyAddress(val);
        if (stackLoc) {
            ETLog("    [RSP+0x%02X] = 0x%016llX  (%s)", i * 8,
                  (unsigned long long)val, stackLoc);
        } else if (g_gameBase && val >= g_gameBase && val < g_gameBase + 0x2000000) {
            ETLog("    [RSP+0x%02X] = 0x%016llX  (game+0x%llX)", i * 8,
                  (unsigned long long)val,
                  (unsigned long long)(val - g_gameBase));
        } else {
            ETLog("    [RSP+0x%02X] = 0x%016llX", i * 8,
                  (unsigned long long)val);
        }
    }

    ETLog("** END CRASH DUMP **");

    return EXCEPTION_CONTINUE_SEARCH;
}


/* ===================================================================
 *  Initialize: resolve API, game functions, install hook
 * =================================================================== */

static void Initialize(void)
{
    void* trampoline = NULL;

    /* -- Resolve Mewjector API --
     *
     * If Mewjector is not available we have no coordination channel, so
     * we fall back to standalone mode: open the shared log file as usual
     * (wiping it) and complain. We can't install hooks without Mewjector
     * either, so there is no risk of two standalone copies fighting over
     * the same trampoline -- both will bail out here.
     */
    if (!MJ_Resolve(&mj)) {
        CreateDirectoryA("mod_logs", NULL);
        g_logFile = fopen("mod_logs\\ElementalTooltipsExpanded.txt", "w");
        ETLog("ElementalTooltipsExpanded.dll loaded (Standalone Mode -- no Mewjector)");
        ETLog("FATAL: Mewjector API not available (need v3+)");
        return;
    }

    /* -- Active-instance claim --
     *
     * Format this DLL's HMODULE as a hex token and try to claim the
     * "ElementalTooltipsExpanded/active" role. First copy to arrive
     * wins; every later copy collides and becomes inert.
     *
     * Losers deliberately avoid:
     *   - opening the shared log file (would wipe the winner's output)
     *   - installing any hooks (would double-hook the icon assembly
     *     function and double-apply the element override)
     *
     * A loser still emits one diagnostic line via OutputDebugStringA
     * plus Mewjector's shared Log so inert state is auditable.
     */
    snprintf(g_instanceToken, sizeof(g_instanceToken),
             "0x%llx", (unsigned long long)(UINT_PTR)g_hSelf);

    if (!mj.RegisterName(MOD_NAME, "active", g_instanceToken)) {
        const char* holder = mj.LookupName(MOD_NAME, "active");
        char line[256];
        snprintf(line, sizeof(line),
                 "[ElementalTooltipsExpanded] Another instance is active "
                 "(winner=%s, this=%s) -- staying inert.\n",
                 holder ? holder : "?", g_instanceToken);
        OutputDebugStringA(line);
        mj.Log(MOD_NAME,
               "Inert: 'active' held by %s (this=%s, hSelf=0x%p)",
               holder ? holder : "?", g_instanceToken, (void*)g_hSelf);
        g_isActive = 0;
        return;
    }
    g_isActive = 1;

    /* We won -- safe to touch shared state now. */
    CreateDirectoryA("mod_logs", NULL);
    g_logFile = fopen("mod_logs\\ElementalTooltipsExpanded.txt", "w");
    ETLog("ElementalTooltipsExpanded.dll loaded [ACTIVE instance, token=%s]",
          g_instanceToken);
    AddVectoredExceptionHandler(1, CrashHandler);
    ETLog("Mewjector API v%d resolved", mj.GetVersion());
    mj.Log(MOD_NAME, "Active: initializing (API v%d, token=%s)",
           mj.GetVersion(), g_instanceToken);

    g_gameBase = mj.GetGameBase();
    ETLog("  Game base: 0x%llx", (unsigned long long)g_gameBase);

    /* -- Binary version check --
     * Read the PE header of the running executable to verify it matches
     * the binary this mod was built against. If the TimeDateStamp or
     * SizeOfImage differ, the game has been updated and all RVAs are
     * likely invalid. We warn loudly but still attempt to proceed.
     * See ElementalTooltipsExpanded.h for the expected values.
     */
    {
        const unsigned char* base = (const unsigned char*)g_gameBase;
        int binaryOk = 1;
        DWORD peOffset = *(const DWORD*)(base + 0x3C);

        if (*(const DWORD*)(base + peOffset) != 0x00004550) {  /* "PE\0\0" */
            ETLog("!! WARNING: Could not locate PE header.");
            ETLog("!! Binary validation SKIPPED -- proceed with caution.");
            binaryOk = 0;
        }

        if (binaryOk) {
            DWORD timestamp   = *(const DWORD*)(base + peOffset + 4 + 4);
            DWORD sizeOfImage = *(const DWORD*)(base + peOffset + 4 + 20 + 56);

            ETLog("Binary check:");
            ETLog("  TimeDateStamp: 0x%08X (expected 0x%08X) %s",
                  timestamp, EXPECTED_TIMESTAMP,
                  (timestamp == EXPECTED_TIMESTAMP) ? "OK" : "MISMATCH");
            ETLog("  SizeOfImage:   0x%08X (expected 0x%08X) %s",
                  sizeOfImage, EXPECTED_SIZE_OF_IMAGE,
                  (sizeOfImage == EXPECTED_SIZE_OF_IMAGE) ? "OK" : "MISMATCH");

            if (timestamp != EXPECTED_TIMESTAMP ||
                sizeOfImage != EXPECTED_SIZE_OF_IMAGE) {
                ETLog("");
                ETLog("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");
                ETLog("!!  WARNING: BINARY MISMATCH DETECTED                         !!");
                ETLog("!!                                                            !!");
                ETLog("!!  The game executable does not match the version this mod   !!");
                ETLog("!!  was built for. The game has most likely been updated.     !!");
                ETLog("!!                                                            !!");
                ETLog("!!  All hooks target hardcoded addresses that are now         !!");
                ETLog("!!  probably wrong. Expect crashes, freezes, or broken        !!");
                ETLog("!!  behavior. This is NOT a bug in dependent mods.            !!");
                ETLog("!!                                                            !!");
                ETLog("!!  Wait for a rebuild against the new binary.                !!");
                ETLog("!!                                                            !!");
                ETLog("!!  Continuing anyway, but things WILL break.                 !!");
                ETLog("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");
                ETLog("");
            } else {
                ETLog("  Binary version: VERIFIED");
            }
        }
    }

    /* Resolve game functions */
    g_gotoAndStop   = (fn_goto_and_stop)(g_gameBase   + RVA_GOTO_AND_STOP);
    g_findChildName = (fn_find_child_name)(g_gameBase + RVA_FIND_CHILD_NAME);
    g_ssoBuild      = (fn_sso_build)(g_gameBase       + RVA_SSO_BUILD);
    g_ssoFree       = (fn_sso_free)(g_gameBase        + RVA_SSO_FREE);

    ETLog("  gotoAndStop   @ 0x%llX", (unsigned long long)(UINT_PTR)g_gotoAndStop);
    ETLog("  findChildName @ 0x%llX", (unsigned long long)(UINT_PTR)g_findChildName);
    ETLog("  ssoBuild      @ 0x%llX", (unsigned long long)(UINT_PTR)g_ssoBuild);

    /* Install hook on icon assembly function */
    trampoline = NULL;
    if (mj.InstallHook(RVA_ICON_ASSEMBLY, ICON_ASSEMBLY_STOLEN,
                        (void*)HookIconAssembly, &trampoline, 20, MOD_NAME)) {
        g_origIconAssembly = (fn_icon_assembly)trampoline;
        ETLog("  Hook installed on icon assembly (RVA 0x%X, stolen %d)",
              RVA_ICON_ASSEMBLY, ICON_ASSEMBLY_STOLEN);
    } else {
        ETLog("  FAILED: Could not hook icon assembly function!");
        mj.Log(MOD_NAME, "FAILED to hook icon assembly at RVA 0x%X", RVA_ICON_ASSEMBLY);
    }

    mj.Log(MOD_NAME, "Initialized - element icons expanded to %d entries",
           (int)ELEM_TABLE_SIZE);
    ETLog("Init complete. %d element entries in table.", (int)ELEM_TABLE_SIZE);
}


/* ===================================================================
 *  DllMain
 * =================================================================== */

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    (void)lpReserved;

    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
        g_hSelf = hModule;
        InitializeCriticalSection(&g_logCS);
        /* Deliberately: no log-file open, no mod_logs creation, no VEH
         * registration yet. Initialize() decides whether this copy is
         * the active instance; losers must leave shared state alone. */
        Initialize();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH)
    {
        if (g_isActive) {
            ETLog("ElementalTooltipsExpanded.dll unloading [was ACTIVE]");
        }
        /* Losers never opened g_logFile, so this is a no-op for them. */
        if (g_logFile) { fclose(g_logFile); g_logFile = NULL; }
        DeleteCriticalSection(&g_logCS);
    }

    return TRUE;
}
