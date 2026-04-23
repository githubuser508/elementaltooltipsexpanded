# ElementalTooltipsExpanded

A [Mewjector](https://www.nexusmods.com/mewgenics/mods/218) mod that expands
element icon rendering on ability cards. Vanilla only renders 11 of the 37+
element types; this mod lets the card template show icons for the rest
(Rock, Metal, Poison, Dust, Blood, Mutate, Napalm, Bloom, etc.) provided
the matching SWF frame labels exist.


## Quick Start

1. Install [Mewjector v3.0+](https://www.nexusmods.com/mewgenics/mods/218)
2. Install [Mewtator v0.5.0+](https://www.nexusmods.com/mewgenics/mods/1)
3. Copy the `ElementalTooltipsExpanded/` folder into your Mewtator `mods/`
   directory. The layout must be:

   ```
   mods/ElementalTooltipsExpanded/
       ElementalTooltipsExpanded.dll
       description.json
       swfs/elements.swf
       swfs/swflist.gon.append
   ```

4. Launch the game — check `mod_logs/ElementalTooltipsExpanded.txt` to verify


## Target Binary

All hook RVAs are hardcoded against a specific Mewgenics.exe build:

| Field          | Value                                                              |
|----------------|--------------------------------------------------------------------|
| TimeDateStamp  | `0x69CC1833` (2026-03-31 18:53:39 UTC)                             |
| SizeOfImage    | `0x01560000`                                                       |
| SHA256         | `c10cb2435874db1e291b949eb226e061512e05f2bc235504a6617f525688b26c` |

The DLL reads the running executable's PE header at load time and logs a
`BINARY MISMATCH` warning to `mod_logs/ElementalTooltipsExpanded.txt` if
the game has been updated. When the game updates, the mod must be rebuilt:
re-verify every `RVA_*` constant in `ElementalTooltipsExpanded.h` against
the new binary and update `EXPECTED_TIMESTAMP` / `EXPECTED_SIZE_OF_IMAGE`
to match.


## Building from Source

Requires MSVC (Visual Studio Build Tools or full Visual Studio).

```
cl /LD /O2 /GS- /W3 /D_CRT_SECURE_NO_WARNINGS ElementalTooltipsExpanded.c /Fe:ElementalTooltipsExpanded.dll
```

Or use `build.bat`, which auto-detects your VS install via vswhere. Pass
`deploy` to also copy the mod files into `%MEWGENICS_DIR%\mods\`:

```
set MEWGENICS_DIR=C:\Program Files (x86)\Steam\steamapps\common\Mewgenics
build.bat deploy
```


---


## What It Does

The vanilla icon-assembly function only checks 11 of the 37+ element enum
bits when drawing ability-card elements. This mod hooks that function with
Mewjector (priority 20, post-call override) and, after the original runs,
re-scans the full element bitmask. For each set bit that vanilla didn't
already display, it calls `gotoAndStop` on the next free `elementN` child
movieclip using the UPPERCASE element name as the frame label.

Three `element0`/`element1`/`element2` slots are available on the card
template, so if vanilla already filled all three there's no room for a
non-vanilla icon and the override is a no-op. Elements whose frame
label is missing from the SWF are skipped; the slot stays on `"NONE"`.

The bundled `elements.swf` is a beta build: it ships four pre-defined
frame labels (`POISON`, `METAL`, `SWIMMING`, `SLIDEFOREVER`), and
`swflist.gon.append` tells Mewtator to load it. More icons can be added
by editing `elements.swf`; see Adding New Element Frames below.


## Adding New Element Frames

For a new element to render, the card-template movieclip in `ui.swf`
(or the appended `elements.swf`) must have a frame labeled with the
UPPERCASE element name (e.g. `POISON`, `METAL`, `SWIMMING`,
`SLIDEFOREVER`) inside each of the `element0`, `element1`, `element2`
child movieclips.


---


## Logging

Writes to `mod_logs/ElementalTooltipsExpanded.txt` relative to the game
directory. Logs the PE-header binary check, hook installation, and each
element-icon placement plus any errors.


---


## Multiple Copies Loaded

If two mods both ship `ElementalTooltipsExpanded.dll` and both get
loaded, the first copy to arrive claims the
`ElementalTooltipsExpanded/active` role in Mewjector's name table and
behaves as usual. Every subsequent copy detects the collision, logs one
line via `OutputDebugStringA` plus Mewjector's shared log, and stays
completely inert -- no hooks installed, no names registered, no writes
to `mod_logs/ElementalTooltipsExpanded.txt`. The winner's log and
runtime state are left untouched.

A loser's diagnostic line looks like:

```
[ElementalTooltipsExpanded] Another instance is active (winner=0x..., this=0x...) -- staying inert.
```

View it with `DebugView` (Sysinternals) or in the Mewjector chainloader
log. No action is needed from the user; the active copy does the work.


---


## Notes

- The hook is a post-call override: vanilla runs first (drawing shell,
  type, damage, mana, movement, and its 11 hardcoded elements), then this
  mod fills any remaining `elementN` slots. Non-vanilla elements never
  displace vanilla ones.
- Musical tag handling is left to vanilla; this mod does not touch it.
- Bits 28 and 34 of the element enum are gaps with no defined element
  and are skipped.


## License

[MIT](LICENSE)
