# Electricity by component

These experimental paths apply to game version 1.2.0.9. For a test in a disposable republic, install a package with the applicable electricity effect and restart the game. The existing factory recipe path has its own setting in each module definition.

| Component | Scope | Native check |
| --- | --- | --- |
| `lighting` | Worker and service lighting in the common operating calculation | 1D5E9C |
| `living` | Worker and customer demand in the same operating calculation | 1D5CFC and 1D5D35 |
| `loading` | 16 vehicle loading calls | 6C587E through 6CAB26 |
| `unloading` | 14 vehicle unloading calls | 6C0AA8 through 6C3E62 |

The exact calls are in [native_power.cpp](../src/native_power.cpp). The parser reads fixed cargo factors at 1287AC and 1287DE. It reads lighting and living factors at 128810 through 1288BD. The shared definition stays unchanged.

The routine at 1D6200 checks power and available stock. A nonzero fourth argument returns the available fraction without a debit. The framework scales the third argument before the check or debit. It keeps the original check flag. For each component, all selected calls must pass the binding check before installation. Living demand has a separate inline calculation. Both living sites must bind before either changes a value. Other electricity paths, including vehicle charging and any independent household calculations, keep their original values.

The [tests](../tests/native_power.cpp) use synthetic calls. Each bridge forwards the original building, check flag and result. The living test also checks the carry flag. No game session has verified the effect on actual power use.

Compare the same building before and after each separate component change. Keep staffing, deliveries and operating conditions constant. For lighting, include a night period. For cargo, compare the same load and vehicle under normal and partial power. Measure total consumption and the component separately. A component reduction cannot predict the total reduction.

## Electricity for heat transfer

Heat transfer electricity is outside the scope of the framework. The game charges the **source** for moving heat. It can charge each stage separately. The framework leaves this charge unchanged at every stage. The electricity component `heating` is available only for calculations. A receiving home has no such charge to change. Keep [indoor heat demand](native-utilities.md#heating) separate.

| Source | Call to `4AE100` |
| --- | --- |
| Heating plant | `4AD651` |
| Pump or heating switch | `4ADA97` |
| Exchanger | `4AE054` |

At `4AE39F–4AE3A9` the game multiplies the proposed heat transfer by approximately 0.003. One GJ is 50 raw heat units. This gives **0.15 raw electrical units per GJ per powered source**. This value is not a reading in MW. At `4AE43C–4AE45E`, the game takes electricity from the source and updates both counters. At `4AE46C–4AE4D4`, it limits the heat transfer to the available fraction and moves the same amount out of the source and into the receiver.

The earlier Heating Rework Test 18d measured 0.03047892 raw electrical units for 0.20317871 GJ at two exchangers. The prediction was 0.03047681. See `wrsr-heat-rework/docs/grid-meter.md` and `build/phase6/test19/grid-audit/audit.log` in that checkout. Those measurements cover the original charge. They do not test a module.

### Worker heating

Four vanilla files contain `$ELETRIC_CONSUMPTION_HEATING_WORKER_FACTOR`. They are `animal_farm.ini`, `gravel_mine_big.ini`, `gravelmine.ini` and `woodcutting_post.ini`. All four also contain `$HEATING_DISABLE`. The executable contains no ASCII or UTF-16LE occurrence of `HEATING_WORKER`. The lighting and living tags are present. The indoor calculation at `4AE6B4` checks power availability through `1D5130`. It does not debit power there. No separate worker heating charge was found.
