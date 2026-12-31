# Cargo handling

The framework checks the cargo hooks when a package changes loading or unloading speed. Restart the game after package changes. The game controls stock, capacity, allocation and distribution office decisions. Module Framework does not change storage limits.

## Evidence

Static analysis on 30 December 2026 used SOVIET64.exe 1.2.0.9. The file SHA-256 matched the shared index for Steam build 26953348.

```
3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28
```

All offsets and relative virtual addresses below are hexadecimal.

- The parser at 126E83 stores the factory type at its local offset +1E18. The building definition holds the type at +368. The parser reads loading and unloading factors at 12C22B and 12C25D into local offsets +24E4 and +24E8. The corresponding definition offsets are +A34 and +A38.
- The station update reads the loading factor at 6C7CDE and the unloading factor at 6C1F37. It interpolates the factor from one before multiplying the current amount. The framework changes only a local quantity. It keeps the original power checks and the shared definition.

See the investigations of [special cargo](investigation-cargo.md) and [storage displays and controls](investigation-service-storage.md). They describe additional paths outside the current hooks.

## Live cargo speed

The [station hooks](../src/cargo_progress.cpp) change the local speed factor at the first read and at the powered read. The first read selects the direct or powered path. On the powered path, the game calculates `1 + (adjusted factor − 1) × available fraction`. A factor of 2 with a 50% upgrade gives 3 at full power, 2 at half power and 1 at zero power. These values apply before other transfer limits. The game retains its direct paths when the power check does not apply.

| Transfer | First load read or hook | First unload read or hook | Filters |
| --- | --- | --- | --- |
| Single resource | 6C7C65 | 6C1EC0 | Resource, family, both or neither |
| Water or sewage | 6C5837 | 6C0A49 | Family or unfiltered |
| Mixed waste | 6C62D6 | 6C125A | Family or unfiltered |
| Whole vehicles and containers | 6C8C43, 6C958B, 6CA2D4, 6CAACC | 6C2CF3, 6C3E09, 6CB720 | Family `vehicles` or unfiltered |
| Cableway cabin replacement | 6C7F32 | 6C1FA8, 6C181D | Applicable cargo filters |

The [site table](../src/cargo_progress.hpp) pairs each first read with its powered read. If a check fails, the affected group retains the game values. All seven object paths form one group. The extender reports a failed group.

For ordinary goods, the hook reads the same slot as the game. Loading uses the table at RBP−68h and index R14. Unloading uses the table at vehicle +3B8h and index RSI. The vehicle definition at +1748h gives the transport class at +8650h. A mixed load has one shared rate. A filter for one ingredient cannot change that rate. A container uses the vehicles family regardless of its contents.

Type 7 cabins can replace the station amount. MBF applies the modifier once to the replacement. The game retains stock limits, free space checks, object progress, ownership, collection timers and separate resource rates.

The [station probe](../tests/cargo_progress.cpp) checks the direct and powered reads. The [cabin probe](../tests/native_transfer_probe.cpp) checks the unload registers. In a disposable republic, compare both directions at equal staffing and power. Repeat at partial power, with a nearly full destination and with a different vehicle class. Check water, sewage and mixed waste separately. Check a carried vehicle and a container. Verify that object ownership and contents survive a save and reload.

### Transport classes

The parser at `12F740` calls `2BD570`. The following class numbers are decimal. Use the vehicle class at definition +8650. A resource name alone cannot identify its class.

| Class | Family |
| --- | --- |
| 0–6 | covered, open, aggregate (gravel), oil, cement, cooler, livestock |
| 7–11 | passengers, concrete, electricity, vehicles, general |
| 12–16 | nuclear1, nuclear2, heating, water, sewage |
| 17–19 | waste, cryo, hypergolic |

Use the vehicle transport class for a family filter. A resource can have more than one transport class.
