# Add a shared water connection to a reservoir

Give a reservoir one inlet, one outlet and one spot where the player
chooses the direction. Each installed connection uses one slot and one
spot. The shared spot can hold only one connection at a time.

Use a Workshop building with water storage and no cableway ports. A connection gives the player
a place to attach a pipe. The building must already support the resource.

## Define the spots

[Build the validator](../../BUILDING.md#commands). Start with the
[reservoir example](../../examples/buildings/mbf_water/mbf.building.jsonc).
The following version also changes the price of an outlet. Save it as
`build/mbf.building.jsonc` for the offline check.

```jsonc
{
  "format": 1,
  "moduleSlots": 3,
  "connections": [
    {
      "id": "water_in",
      "accepts": ["WATERPIPE_INPUT"],
      "position": [-0.09, -3.11, -2.9],
      "directionPoint": [-0.09, -3.11, 3.1]
    },
    {
      "id": "water_out",
      "accepts": ["WATERPIPE_OUTPUT"],
      "position": [-0.11, -3.11, 2.94],
      "directionPoint": [-0.11, -3.11, -3.06]
    },
    {
      "id": "water_shared",
      "accepts": ["WATERPIPE_INPUT", "WATERPIPE_OUTPUT"],
      "position": [-2.9, -3.11, 0],
      "directionPoint": [3.1, -3.11, 0]
    }
  ],
  "connectionCosts": {
    "WATERPIPE_OUTPUT": {"workdays": 3, "materials": {"steel": 0.6}}
  }
}
```

- Use local coordinates `[X, Y, Z]` in metres. Here the pipes are 3.11 m
  below the model origin. Adjust the points to fit your model.
- Put `position` at the pipe end. Put `directionPoint` towards the building.
  Change X or Z between the two points.
- Give each spot a unique ID. Keep permanent connections in `building.ini`.
  Do not repeat them in this file.
- The [price](../connection-types.md#construction-cost) applies to both
  possible outlet positions. With the default settings, an inlet still
  costs 4 workdays, 0.4 t of steel and 0.5 t of concrete.

## Check the file

Run this command in PowerShell from the repository root.

```powershell
./build/Debug/mbf_validate.exe --building build/mbf.building.jsonc
```

Expect `3 spots, 3 module slots`. To limit the player to two connections,
set `moduleSlots` to 2. Repeat the check. Expect `3 spots, 2 module slots`.
The player can use two of the three positions. Change the value back to 3
for the game test.

## Check the choice in a disposable republic

1. Close the game. Put the file beside `building.ini` in your local item.
   Use `media_soviet/workshop_wip/<item>/<building>/mbf.building.jsonc`.
   This file is separate from the [package manifest](factory-package.md).
2. [Install the framework](../private-build.md#install-the-plugin).
   Keep `ModuleConstruction=1`.
   Restart the game. Use a building that supports reconstruction and turn
   on maintenance to check the price.
3. Complete the reservoir. Open **Modules**. Select **+** and **Water output**.
   Check the bill for 3 workdays and 0.6 t of steel.
4. Set the quantity to one. Select **Install**. The outlet and the shared
   spot should have bright markers. The inlet should have a grey marker.
   Select the shared spot.
   Let the [construction office](../construction.md) finish the order.
5. Select **Water input**. Only `water_in` should still accept it. Install
   the inlet there. Connect a water source to the inlet and a consumer to
   the outlet. Check [water flow](../connection-types.md#resource-flow-test).
6. Save to a folder and reload. Check the connections and the flow again.
   Remove a pipe before you remove its connection module.

Keep the IDs and coordinates of spots that have connections or orders.
A change can block [save recovery](../transformer-ports.md#save-compatibility).
For other networks, see [connection types](../connection-types.md#define-connections)
and [power connections](../transformer-ports.md#define-power-connections).
