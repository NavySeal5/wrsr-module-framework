# Recipe inputs and outputs

This adapter uses the shared recipe for factories (6), power plants (0x11) and heating plants (0x46). It also handles mine rows and selected treatment inputs. It operates on temporary recipe results and copies of the building window lists. It does not change a shared building definition. The owner must verify the effects in a disposable republic before release.

## Evidence

On 30 December 2026 the SHA-256 of the installed SOVIET64.exe was `3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`. The shared index identifies version 1.2.0.9. The following addresses are hexadecimal RVAs.

- Calls at 1566B8, 1D20D4 and 4AD034 use the same recipe routine at 1EC7B0. The output parser reads a resource and a coefficient at 12967A. The input parser does this at 12985A. These paths can multiply the coefficient by the worker count at 1296C0 and 12988C.
- The factory calls 18FCA0 at 1ECAA6, then checks the result with 18ED90 at 1ECAB4. The shortfall path calls 18FCA0 at 1ECBE5 and checks the updated result at 1ECC86. Both calls use one immutable snapshot for this building and tick.
- The [production study](production-study.md#electricity-consumption) identifies the result vector at +8 through +10, stride 28. Each entry has a signed amount at +0 and a resource pointer at +8. The existing installation material check reads a resource name from the first 32 bytes.
- The timed input parser compares the tag at 129A1E and scales the amount at 129A8D. The recipe combines ordinary and timed inputs. The game files in the local scan included 81 factories. Two ordinary input declarations and 47 timed input declarations used `eletric`. The resource name alone cannot identify the input kind.
- The adapter uses original building facts to select the input kind. It leaves absent and ambiguous inputs unchanged. A mirrored asset can use its base definition. An external production source retains control.

## Supported calculation

Use `mbf:production`, `mbf:consumption` and `mbf:consumption_per_second` on equipment in a managed grid. Specify `resource`, `family` or both. Omit both to select all applicable rows. A specific storage declaration takes priority over a generic one. When the design has no applicable declaration, a unique resource family supplies the default. Ambiguous families cannot match a family filter.

Use `mbf:flat` for a change in the original building file units. The framework adds the flat changes to the design coefficient, then applies the additive and multiplicative percentage groups. Each applicable module contributes once per row. The adapter divides the new coefficient by the original coefficient and multiplies the temporary amount by that ratio. This keeps the current staff, time and shortfall adjustments.

For example, a steel output coefficient of 8 with a flat grant of 2 and a 20% bonus becomes 12. The ratio is 1.5. If the current step produced 4 units, the adjusted output is 6 units. Negative results have a lower limit of zero.

A flat change requires a single positive coefficient for that resource and direction. Missing, malformed and repeated coefficients disable the flat change. Percentages can still apply. An input that has both ordinary and timed declarations stays unchanged. A timed input modifier on electricity combines with the separate electricity multiplier. Do not define the same saving twice.

Other stacking groups remain outside this adapter. Input changes require published building facts. The scalar property API has no resource selector.

## Mines and treatment plants

- Mines (7) build the result at 1CC7FC. The game resets the electricity input at 1CC80D. The adapter applies resource changes once after this reset and before the stock check at 1CC81A. Woodcutting posts use a separate path. Wells and surface intakes do not use this recipe.
- Water and sewage treatment plants (0x61 and 0x62) use 1E93DF. The adapter changes only independent input rows, such as chemicals and electricity, before the stock check at 1E93ED. The game splits the output by quality at 1927B7–192813. It balances the result against the usagewater input at 192D92 and excludes that input from the ordinary rows at 193034. The adapter keeps the original water and usagewater rows and all output rows.
- The treatment panel splits inputs into two temporary lists. The adapter checks that each row belongs to the selected plant's input list before applying the display modifiers at 7DAF19, 7DAF9A, 7DB1A3 and 7DB224. Water treatment reaches full staff contribution at half of its original effective staffing requirement. Extra jobs do not raise that ceiling.
- The same limits apply when the game requests the shared input and output lists. The mine takes its workday coefficient from the first output. At 1CC8B0, MBF applies the matching recipe factor to the local coefficient after the stock check. The hook repeats the original multiply and store. For zero output, it keeps the original divisor for later calculations. The game writes each history sample and averages ten samples. Older samples keep their original values. Run the simulation after installation or removal. Check actual stock and the window separately.
- The alternate simulation paths at 1E9313 and 1EC82D have their own staffing checks. Resource changes apply only to the verified recipe calls above.

## Checks

The synthetic [recipe tests](../tests/production_recipe.cpp) exercise matching, the signed amounts, timed input selection, family filters, flat adjustments, wear weights and malformed rows. The game test is pending.

1. Choose two identical factories with the same staffing, input stocks and free output space. Record each displayed maximum and each stock change for one game day.
2. Install a 10% output bonus for one resource and a 25% reduction for one input at the first plant. Check both plants and all other rows.
3. Test a timed electricity reduction with and without a separate production rate modifier. Compare the recipe row separately from worker consumption.
4. Force a material shortfall and a full output store. Check for negative inputs, excess stock and repeated scaling. Save and reload, remove the module and check the original values.
5. Apply an output change to a coal mine and a timed electricity change to an oil well. Check the mine history and stock separately. Reduce chemical use at a treatment plant. Compare water quantities and quality with an identical plant at equal supply.
