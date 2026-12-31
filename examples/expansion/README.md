# Test a category expansion

Use this offline example to test slot permissions. The [design](steel.ini) contains only the fields for this test. It is not a complete game building.

From the project root, run these commands after a Debug build.

```powershell
$validator = './build/Debug/mbf_validate.exe'
$design = @('--design', 'steel_works', 'examples/expansion/steel.ini', '--source', 'vanilla')
$owner = 'examples/expansion/industry/mbf/manifest.jsonc'
$upgrade = 'examples/expansion/upgrade/mbf/manifest.jsonc'
$denied = 'examples/expansion/unauthorized/mbf/manifest.jsonc'
& $validator @design $owner
& $validator @design $owner $upgrade
& $validator @design $owner $denied
```

1. The [owner](industry/mbf/buildings.jsonc) selects factories that produce steel. The fixture has 125 worker places. One slot per 50 workers gives two slots after rounding down. The category contains the choice `industry:drive`.
2. The [permitted extension](upgrade/mbf/buildings.jsonc) uses the same named selector. It adds one permanent slot and the choice `upgrade:variable`. Look for `Category industry:motor slots 3` and both module IDs. This change applies before module installation.
3. The [invalid extension](unauthorized/mbf/buildings.jsonc) declares the required package. The owner shares the category, but only `upgrade` has permission to add slots. Expect a nonzero exit code and `cannot extend industry:motor`. The framework skips the complete contribution, including `unauthorized:oversize`. To allow only a new module, remove the `extraSlots` line from a copy of the invalid example.

Use `./scripts/check-extension-examples.ps1 -Preset Debug` to check these cases and both manifest orders. Keep the invalid package out of game installations.
