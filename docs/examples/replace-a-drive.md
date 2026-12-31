# Replace the main drive in a coal processing plant

Use the [factory package](factory-package.md) to test a dependency and a
replacement cost. The controller needs the main drive. You must remove the
controller before you can replace that drive with a turbine.

## Load the example

Use a new, disposable republic. Complete steps 1 to 4 of the
[installation guide](../private-build.md#install-the-plugin).
Use Vanilla UI Extender 1.21 or later for both windows.

1. Close the game. Use a local test item with a numeric folder name under
   `media_soviet/workshop_wip`. Create an `mbf` folder in the item.
   Copy the three files from [examples/package](../../examples/package)
   into it. Keep the existing `workshopconfig.ini` of your item.

   ```text
   <item>/
     workshopconfig.ini
     mbf/
       manifest.jsonc
       equipment.jsonc
       buildings.jsonc
   ```

2. In `tesmioloader/plugins/ModularFramework.ini`, set these keys in the
   existing section. Leave the other keys unchanged.

   ```ini
   [ModularFramework]
   ModuleConstruction=1
   ```

3. Restart the game. Start the test republic with maintenance on.
   Look for `package sample 0.1.0 accepted equipment=3 profiles=1` in
   `tesmioloader.log`. The framework registers packages when it first loads a world.

If the package is missing, check the [scan locations](../package-scan.md#locations).
Only one profile can use `coal_processing`. Another plugin or package can
already have a profile for it. The Debug option `ProductionTest=1` also uses this asset.

## Check the dependency

1. Open **Module Library** in the left sidebar. Search for **Main drive**.
   Check the compatible building. Complete a coal processing plant of that type.
2. Connect a construction office. Enable reconstruction and automatic search.
   Supply workers, steel and mechanical components.
3. Open **Modules**. In **Machines**, the main drive uses two of four slots.
   Select **+** in a free slot. Select **Drive control**. Set **Quantity** to
   one and select **Install**. Wait for the order to finish.
4. Select the main drive. Select **Replace**, then **Turbine drive**.
   Check for **Required by Drive control**. The turbine fits the two slots,
   but the controller requires the exact ID `sample:drive`. Select **Cancel**.

## Check the price and the result

1. Select **−** on **Drive control** and confirm **Remove**. The game
   selects the waste destination. A full bin does not stop removal.
   With waste management off, removal produces no waste.
2. Select **Main drive**, **Replace**, then **Turbine drive**.
   Expect **3 workdays and 0.4 t of mechanical components**.
   Confirm **Replace**. The main drive stays active until the exchange.
3. Wait for the order to finish. Check that the turbine uses the first two
   slots and that two slots are free. Select **+** and inspect **Drive control**.
   Check for the message `Install a drive.` Cancel the selection.
4. Use **Save As** with ZIP compression off. Restart the game and load the
   new folder. Check the turbine and the free slots again. Keep the package active for this save.

## How the profile sets the price

Find `sample:turbine` in [buildings.jsonc](../../examples/package/buildings.jsonc).
The new module lists the old module in `replacements`.

```jsonc
"replacements": [{
  "equipment": "sample:drive",
  "bill": {"workdays": 3, "materials": {"mcomponents": 0.4}}
}]
```

This price applies only when you replace the main drive with the turbine.
If you install a turbine in empty slots, the [profile rules](../profiles.md#in-the-game)
give it the default bill of 2 workdays and 0.2 t of steel. The turbine has no
regular bill, and another module in this profile has one.

For more options, see [construction orders](../construction.md#installation-queue),
[replacement rules](../building-modules.md#replace-a-module) and
[removal waste](../native-waste.md#configure-module-removal).
