# Module Framework thumbnail

The [Workshop preview](../previewimage.png) is 512 × 512 pixels. It uses the framework's
96 × 96 pixel PNG files at their original size. The red plus sign marks a free slot.

| Slot | Connection | File | Top left (x, y) |
| --- | --- | --- | --- |
| 1 | High voltage | [hv.png](../../transformers/media_soviet/gui/mbf/connections/hv.png) | 24, 392 |
| 2 | Water input | [waterpipe_input.png](../../connections/media_soviet/gui/mbf/connections/waterpipe_input.png) | 148, 392 |
| 3 | Conveyor output | [conveyor_output.png](../../connections/media_soviet/gui/mbf/connections/conveyor_output.png) | 270, 392 |

The [full image](thumbnail.png) is 1254 × 1254 pixels. It uses the same icons at 235 × 235 pixels.
The large icons use the [transformer](../../transformers/source/hv.png), [pipe](../../connections/source/waterpipe.png)
and [conveyor](../../connections/source/conveyor.png) source files with the arrows from
[the connection export script](../../connections/export.ps1).

## Image edits

The built-in image generator supplied the blank slot backgrounds and the new title.
The export kept the original buildings, lines, slot frames and plus sign.

### Slot backgrounds

Prepare the background layer for exact placement of three existing game sprites in this supplied square thumbnail. Only erase the contents of the first three bottom slots. Remove the transformer, both gears, the conveyor, and all their shadows, leaving the inside of these three rectangles completely blank. Restore the same smooth, pale warm ivory paper and very faint printed grain as in the fourth slot. Do not introduce any objects, symbols or text in those empty squares. Keep all four thin dark red rectangular frames in precisely their existing positions and preserve the red plus sign in the fourth slot. Everything else must stay unchanged, including the complete title, three buildings, landscape, connecting line, margins, colours, proportions and square crop. This is a background for separate PNG assets. Do not draw any new icons.

### Title

Edit only the black top line of text in this supplied square cover. Change that first line to the single word “MODULE” in uppercase. Exact spelling M O D U L E. The finished title must read “MODULE” above “FRAMEWORK”, only two words in total. Keep MODULE bold, dark charcoal, centred and generously letterspaced. Fill some space beside it with two simple thin horizontal dark red rules, one left and one right. Keep the same warm ivory paper. Leave the red word FRAMEWORK exactly as it is. All changes must be strictly within the top 10 percent of the canvas. Keep everything below the first line pixel-identical including the townscape, three buildings, connector diagram, blank equipment frames, plus sign, colours, framing, resolution, proportions and layout. The first three slots must remain empty for game assets during export. No new symbols or text.
