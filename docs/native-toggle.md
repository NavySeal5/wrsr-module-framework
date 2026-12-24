# Native expand and collapse control

Scope is the [inspected SOVIET64 build](native-sections.md). All addresses are hexadecimal RVAs.
This is a read-only analysis. It does not enable a game binding.

## Control contract

The [27 direct calls](section-inventory.md) use the control at 72AAF0.
The following interpretation comes from the control and the maintenance caller at 7B2957.
The x64 locations describe the caller immediately before CALL.

| Location | Value | Evidence |
|---|---|---|
| RCX | Game UI context | Holds the two texture references and input state |
| RDX | Current window | The control checks the byte at +20 before interaction |
| XMM2 | X coordinate, float | First coordinate of the shared panel |
| XMM3 | Y coordinate, float | Second coordinate of the shared panel |
| RSP+20 | Collapsed flag, low byte | Zero selects minus. One selects plus. |
| RSP+28 | Unscaled side length, float | The control multiplies it by the float at 9DC08C for both dimensions |
| AL on return | New collapsed flag | The function returns the input or its inverse. It does not return a click event. |

The loader stores editor/button_plus.png at context+B500 and editor/button_minus.png at context+B508.
The control selects the texture before it tests the mouse. It uses a shared panel at A08070.
The default white tint has alpha 0.8. A hit on an enabled window sets alpha to 1.
The code calls GetMouseSolid and C3D_PANEL2D::Collision. It checks the input byte at A9EF51.
When the checks pass, it calls 422E60 with gui_click and inverts the flag.
C3D_PANEL2D::Draw runs once. The helper does not draw a title or move the layout cursor.
It does not explicitly consume the input byte. Test click propagation and clipping in the game.

## Maintenance as a template

Let x and y be the floats at the third and fourth pointer arguments of 7B2820. Let s be the UI scale.
The caller adds 5s and then 10s to the original y for the button. It passes x minus 20s and a side length of 30.
At the sampled scale of 0.8, the panel side is 24 coordinate units. Do not apply the scale twice.
The title starts at x and y plus 4s. The caller measures the string, gets label 4141 and
calls PrintLeftUnicode at 7B2A25 with color FF990000. The format is a wide string placeholder followed by a colon.
The caller advances by another 25s after the initial 5s and adds space for content.
It writes the final vertical position at 7B424F. Check row height and clipping before using these values.

Use one ModuleSection per window. On the UI thread, update it from a current snapshot.
For a visible section, pass the inverse of expanded() as the collapsed flag.
Compare AL with that input. Only call toggle(drawnKey) if they differ. Use the accepted model state for the body.
Do not write maintenance state at window+30F or the shared maintenance preference at A2B8EE.
Keep the title and counts in framework-owned text. Use a constant format and a separate string argument.
Use the active game font and import chain. The control uses shared mutable data. Do not call it from a worker or a second layout pass.

## Live checks on 21 December 2026

Republic MCP attached to PID 38456 and checked the executable hash from the native section report.
All 14 samples below matched. The loaded engine was C3DDLL64.dll in the game directory.
Its SHA-256 was 3CDA80AB81BA3F30ACFB972C3C71CAF460FDC618548F9F87E88D0AAB2B96FA26.
The following table shows the first destination in each sampled import slot. A loaded mod can change the chain.

| EXE import slot | Function | Loaded destination and RVA |
|---|---|---|
| 8B1908 | GetMouseSolid | C3DDLL64 +7CC80 |
| 8B18F0 | Collision | AdvancedMapGenerator +3BF0 |
| 8B1900 | Draw | EarthworksPlanning +AD790 |
| 8B1920 | PrintLeftUnicode | ExtraTooltips +4690 |
| 8B1930 | GetString | ExtraTooltips +2190 |
| 8B1918 | PrintRightUnicode | C3DDLL64 +57F30 |

The three DLLs loaded from D:\SteamLibrary\steamapps\workshop\content\784150\ followed by these paths.

| Path | SHA-256 |
|---|---|
| 3843110144/plugins/AdvancedMapGenerator.dll | 8381B72B9E211E42C05C2A56729BA94611B80059BEFCDCDF4A470E5C23E6B161 |
| 3839682596/plugins/EarthworksPlanning.dll | 265E5E3C439272C3A5BAED378E7ECEEB9970EAA72BD5AB4D28C7552DE1754C57 |
| 3849414853/plugins/ExtraTooltips.dll | 741B696021D6C8316CAE9B8B099A8BA70D44F5E4500515AA412F16AB43901072 |

Local source shows forwarding in map_menu.cpp (MapIconCollision), game_underlay.cpp (HookedPanelDraw)
and font_trace.asm. Source equivalence to the loaded binaries was not tested.
Keep current destinations. Do not replace these imports to add a section.
Verify the target modules and call chain again for each supported build.

## Pending owner test

First compare a maintenance click with its returned flag, window identity and cursor in a disposable republic.
Check for repeated layout passes. Then test one read-only Modules header on a verified plant.
Test a held click, an overlapping window, a clipped button, two UI scales and a construction tool.
Confirm that the tool does not act and that the other window keeps its state.
No click, native call, patch or installation occurred in this investigation.

## Sampled bytes

```text
72aaf0 48 89 5c 24 08 48 89 74 24 10 57 48 83 ec 60 0f
72ab22 f3 0f 10 05 62 15 2b 00 f3 0f 59 84 24 98 00 00
72ab9c 48 8b 8f 08 b5 00 00 eb 07 48 8b 8f 00 b5 00 00
72abbe ff 15 44 6d 18 00 0f 28 de 48 8d 0d a2 d4 2d 00
72abd4 ff 15 16 6d 18 00 84 c0 74 3a 80 7e 20 00 74 34
72ac0e e8 4d 82 cf ff 84 db 0f 94 c3 f3 0f 10 1d e0 68
72ac3e ff 15 bc 6c 18 00 48 8b 74 24 78 0f b6 c3 48 8b
7b2957 e8 94 81 f7 ff 0f b6 15 8b 8f 27 00 0f b6 c8 41
7b2a25 ff 15 f5 ee 0f 00 f3 44 0f 10 05 58 96 22 00 41
7b424a f3 45 0f 5f e1 f3 45 0f 11 24 24 48 8b 4d 98 48
2b7f32 48 89 86 00 b5 00 00 45 33 c9 45 33 c0 c7 44 24
2b7f74 48 89 86 08 b5 00 00 45 33 c9 45 33 c0 c7 44 24
8e6c50 65 64 69 74 6f 72 2f 62 75 74 74 6f 6e 5f 70 6c
8e6c20 65 64 69 74 6f 72 2f 62 75 74 74 6f 6e 5f 6d 69
```
