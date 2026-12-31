# Production study of more building types

Static study, 23 December 2026. Executable build 26953348, SHA-256
`3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`.
No game check confirms these results. The hooks for treatment plants and
mines were added on the same day. See [effects](effects.md#recipe-scaling-of-one-building).
All addresses are RVAs. The dispatcher is 0x1523B0. Building +0x318 points to
the type definition. The definition has the type at +0x368, the subtype at
+0x370, the input rows at +0x898 and the output rows at +0x8C8.

## Results

| Type | Tick | Place for the factor | Work |
|---|---|---|---|
| Electronics factories | 0x1EC7B0 | Present hook | Game test only |
| Power plants (0x11) | 0x1D20A0, then 0x1EC7B0 | Present hook | Game test, grid limit |
| Treatment (0x61, 0x62) | 0x1E92D0 | 0x192450, return 0x1E93E4 | Hook added |
| Mines (7) without wood | 0x1CC4F0 | 0x18FCA0, return 0x1CC801 | Hook and window correction added |
| Water wells (0x5C) | 0x1A1CE0, then 0x1CA000 | Timer call at 0x1CA8DF | New method |

One hook design is not sufficient. Wells have no recipe call.

### Factories with year factors

0x1261B0 writes the recipe rows from the base rows +0x8B0 and +0x8E0. The
only call is at 0x31971B. The tick does not apply the year again. A scaled amount
contains the year factor once. Do not keep a copy of the row values.

### Power plants

See the [local storage study](power-storage.md) for the supply factor,
the transfer limit and the test for a stopped plant.

The electricity output is a normal output row (multiply at 0x191606). The
present hook scales the fuel and the electricity output by the same factor.
The wind factor at 0x18EBCF and the sun factor at 0x18EC53 are in the rate
function 0x18E6B0. The hook thus covers wind and solar plants also.
The call at 0x1D2779 sends the electricity to the grid. The study
reports a limit from the storage capacity of the plant. A large factor can
reach this limit. Measure it in the game.

### Water and sewage treatment

0x192450 has the same signature as 0x18FCA0. The first 16 bytes are
`48 8B C4 F3 0F 11 58 20 48 89 50 10 55 53 56 57`. The callers are
0x1E93DF (tick) and 0x7D788B (window). Scale only the first one.
0x18ED90 gives a ratio from the stock and the free storage after the scaling.
Thus a factor above 1 must not overdraw the inputs or fill the storage above
its limit. The study found no effect on the water quality.

### Mines

The amount at 0x1CC7FC is time / 60 × rate × quality. The rate contains the workers
and, for gravel and bauxite, the excavators. Oil uses the same path.
Building +0xDDC gets the output before our factor. The window 0x7C4190
shows the average at +0xDE0. The hook of 0x1CC4F0 corrects +0xDDC, the last
history value and the average at +0xDE4. The game copies +0xDE4 to +0xDE0.

The game reads the first output coefficient at 0x1CC5DC. It multiplies the rate after the storage check by this coefficient at 0x1CC8B3. The window reads +0xDE0 at 0x7C5F8A. MBF uses the factor of the matching positive resource row after the electricity adjustment. It combines that factor with the operating rate for the new sample only. The previous nine samples and the shared coefficient stay unchanged.

Subtype 4 is the woodcutting post. It goes to 0x1CCAD0 at 0x1CC7D6 and does
not reach the recipe call. It stays out of scope without a special check.

### Water wells

Subtype 8 is a well. Subtype 9 is the surface intake. Both use 0x1CA000. Its only
caller is 0x1A1D51. The rate goes to building +0xDDC at 0x1CA836 or 0x1CA85D.
The amount is time / 60 × +0xDDC at 0x1CA8EE. The free storage limits it later.

Proposal: wrap 0x1CA000 to keep the building in a thread-local value.
Replace the timer call at 0x1CA8DF (`FF 15 4B 67 6E 00`). The replacement
multiplies +0xDDC once and returns the native time. This changes the amount
and the window value. It does not write the shared definition and needs no
assembly code.

## Electricity consumption

`$CONSUMPTION_PER_SECOND` is a normal input row. The parser multiplies the value by
60 at 0x129A8D and adds it to the input rows. The result depends on the type.

| Type | Native behaviour with a scaled amount | Work for the other choice |
|---|---|---|
| Factories, treatment | Electricity increases with the factor | Divide the electricity entry by the factor |
| Mines | No increase. 0x18FB60 writes the entry again from time only | Multiply the entry after 0x18FB60 |
| Water wells | No increase. Separate code at 0x1CA5AD and 0x1CA755 | Scale the time at these two calls |

- An entry of the recipe result has a stride of 0x28, the amount at +0 and
  the resource at +8. World +0xC370 contains the pointer to the electricity
  resource. The code makes the amounts of inputs negative. For a power plant, do not change the output entry.
- The electricity for each worker is separate (0x1D5C30, with the
  `ELETRIC_CONSUMPTION_*_WORKER_FACTOR` values). It does not follow
  production. Lamps are also separate (0x1D6680). Coal, iron, uranium,
  bauxite and gravel mines have no `CONSUMPTION_PER_SECOND` in the vanilla
  files. For them, the choice has no effect unless it includes the workers.

## Second tick path

Factories, power plants and treatment plants use 0x1E9EC0 or 0x1E6280 when
world +9 and the byte 0xA9EC7A are set. The byte is in the input object at 0xA9EC50. The
offset agrees with the left Shift key in the DirectInput table. This is
probably a developer function. The hooks do not cover it.

## Open points

- Measure the electricity with both choices in the game.
- Find the meaning of building +0xE30 in the well code (0x1CC3C1).
- Find what 0x1F7B30 samples for the water quality.
- Measure the grid limit of a power plant with a factor above 1.

The disassembly tool and the notes are in `build/production-study`. Git does
not track this folder.
