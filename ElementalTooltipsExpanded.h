/*
 * ElementalTooltipsExpanded.h - Expand element icon rendering
 *
 * Hooks the icon assembly function to check ALL element bitmask bits
 * instead of the vanilla hardcoded 11.  Fails silently if the SWF
 * frame label doesn't exist for a given element.
 *
 * Build: run build.bat
 */

#ifndef ELEMENTAL_TOOLTIPS_EXPANDED_H
#define ELEMENTAL_TOOLTIPS_EXPANDED_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>


/* ===================================================================
 *  Ability struct offsets
 * =================================================================== */

/* Element bitmask fields: OR'd together to form the full mask */
#define ABIL_ELEM_A          0x358
#define ABIL_ELEM_B          0x4a8
#define ABIL_ELEM_C          0x600

/* Tag vector for "musical" check */
#define ABIL_TAG_VEC         0x870


/* ===================================================================
 *  Target binary
 * ===================================================================
 *
 *  All RVAs below were discovered against a specific Mewgenics.exe
 *  build. If the game updates, these addresses will shift and the
 *  mod will crash or misbehave. The runtime check in Initialize()
 *  reads the PE header of the running executable and warns loudly
 *  in the log if it does not match.
 *
 *  Current target: Mewgenics.exe built 2026-03-31 18:53:39 UTC
 *      TimeDateStamp  = 0x69CC1833
 *      SizeOfImage    = 0x01560000
 *      SHA256         = c10cb2435874db1e291b949eb226e061
 *                       512e05f2bc235504a6617f525688b26c
 *
 *  When rebuilding against a new binary:
 *    1. Re-verify every RVA_* constant below against the new .exe
 *    2. Update EXPECTED_TIMESTAMP and EXPECTED_SIZE_OF_IMAGE to match
 * =================================================================== */

#define EXPECTED_TIMESTAMP      0x69CC1833
#define EXPECTED_SIZE_OF_IMAGE  0x1560000


/* ===================================================================
 *  RVAs: offsets from game base
 * =================================================================== */

/* Hook target: icon assembly function (5400 bytes) */
#define RVA_ICON_ASSEMBLY    0x2b1340
#define ICON_ASSEMBLY_STOLEN 14

/* Game utility functions we call directly */
#define RVA_GOTO_AND_STOP    0x996ee0   /* SWF gotoAndStop(label)           */
#define RVA_FIND_CHILD_NAME  0x59df0    /* find child by string name        */
                                        /* NOTE: 2-arg wrapper that FREES   */
                                        /* the input SSO after lookup       */
#define RVA_SSO_BUILD        0x52640    /* SSO string constructor            */
#define RVA_SSO_FREE         0x522d0    /* SSO string destructor             */


/* ===================================================================
 *  Element enum: bit positions in the bitmask
 *
 *  bit N  =>  mask (1u << N)
 *  Enum value 0 ("None") has no bit.
 * =================================================================== */

#define ELEM_MAX_BIT  37   /* highest enum value with a defined element */
#define MAX_ELEM_SLOTS 3   /* SWF only has element0, element1, element2 */

/*
 * Lookup table: enum value -> UPPERCASE frame label string.
 * Indexed by enum value (0-37).  NULL entries mean "skip".
 * Defined in the .c file.
 */
extern const char* g_elemFrameLabels[];


/* ===================================================================
 *  Function pointer typedefs
 * =================================================================== */

/*
 * Icon assembly function.
 * Signature from Ghidra decompilation:
 *   void FUN_1402b1340(longlong param_1, longlong param_2, int param_3)
 *
 * param_1 (rcx) = ability pointer (has +0x600/+0x4a8/+0x358 bitmask fields)
 * param_2 (rdx) = movieclip parent container (findChildName target)
 * param_3 (r8d) = icon variant / context integer (0, 10, 11 observed)
 */
typedef void (*fn_icon_assembly)(void* ability, void* movieclip, int variant);

/* SWF gotoAndStop: sets a movieclip to a named frame label */
typedef void (*fn_goto_and_stop)(void* movieclip, void* labelSSO);

/* Find child movieclip by name (returns movieclip* or NULL)
 * 2-arg variant at RVA 0x59df0, used by the icon assembly
 * function for element child lookups specifically */
typedef void* (*fn_find_child_name)(void* parent, void* nameSSO);

/* SSO string helpers */
typedef void* (*fn_sso_build)(void* outSSO, const char* str);
typedef void  (*fn_sso_free)(void* sso);


/* ===================================================================
 *  Logging
 * =================================================================== */

void ETLog(const char* fmt, ...);


#endif /* ELEMENTAL_TOOLTIPS_EXPANDED_H */
