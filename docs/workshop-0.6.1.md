# Module Framework 0.6.1 (private draft)

## Workshop description draft

[Steam Workshop BBCode](WORKSHOP-DESCRIPTION.txt)

# Module Framework

**Customize your buildings with installable modules.**

Module Framework allows mod authors to add equipment and upgrades to existing buildings in Workers & Resources: Soviet Republic. Each building has its own inventory, so you can customize individual buildings throughout your republic.

Upgrade a factory's production equipment, improve the efficiency of a heating plant or install pollution filters in a mine. The available modules depend on the mods you install.

## Features

- Install, replace and remove individual modules.
- Compare available modules in the Module Library.
- Check installation costs, requirements and effects before committing.
- Use construction offices to deliver materials and install equipment.
- Manage equipment wear and maintenance.
- Add additional connections to supported buildings.
- Generate waste when removing equipment.
- Save installed modules independently for each building.
- Combine modules from different mods in the same building.

See the [full list of supported effects on GitHub](https://github.com/NavySeal5/wrsr-module-framework/blob/9770be1c337e166ba72740d3c48f745183128868/docs/builtin-properties.md).

## Module maintenance

With game maintenance enabled and the default framework settings, construction offices can service your modules. Open **Module maintenance** below the building's usual maintenance panel to see wear, required workdays and materials.

Each building tracks wear separately for each module category. If you add a second boiler when the first is at 40% wear, both boilers share that 40% wear. Wear increases even when the building is idle. It does not reduce production.

Select **Service** to request work manually. For automatic service, enable automatic search and **Machine replacement** at a construction office. When several categories reach the office's machine wear threshold, the framework requests service for the most worn category first.

Service costs depend on wear and the installation costs of all modules in the category. A building can service one category at a time. Completed service resets that category's wear to zero.

## For mod authors

Module Framework provides a shared system for creating and managing building upgrades.

You can create modules using simple JSONC definitions, without writing a DLL. For more advanced functionality, you can implement custom effects and behaviours through the C++ API.

See the [mod author documentation and examples on GitHub](https://github.com/NavySeal5/wrsr-module-framework/tree/9770be1c337e166ba72740d3c48f745183128868#tools-for-mod-authors).

## Requirements

- Workers & Resources: Soviet Republic 1.2.0.9
- TesmioLoader with API 4
- Vanilla UI Extender 1.21 or newer
- At least one compatible mod that provides modules

## Compatibility with other mods

**Module Framework interacts with many different game systems. Mods that modify the same game functions may cause incompatibilities.**

Potential areas of conflict include the following systems.

- Production, mining, resource consumption and treatment plants
- Staffing, housing, public services and passenger stations
- Cargo loading and unloading, including water, waste and vehicles
- Electricity, heating, water, sewage and building connections
- Pollution, waste generation and disposal
- Construction office assignments, funding, reconstruction and maintenance
- Building windows, controls and production displays
- Simulation time, saving and loading

## Installation

1. Install TesmioLoader.
2. Subscribe to Vanilla UI Extender and Module Framework.
3. Subscribe to compatible module mods.
4. Restart the launcher and enable the required plugins.

The framework automatically detects installed module packages.

## Important save information

**Disable ZIP compression for both manual saves and autosaves.**

The framework stores additional information inside your republic's save folder. ZIP compression excludes this information.

Always back up your complete save folder before updating or removing mods.

## Source code and license

Module Framework is open source under the GNU General Public License v3.0.

The Workshop item includes the complete source code, license and build instructions.

[GitHub repository — link pending publication]

## Change note draft

Manage equipment in individual buildings, compare modules in the Module Library and request maintenance by module category.

## Private preparation

Run `./scripts/verify.ps1` and `./scripts/verify.ps1 -Preset Release -Full -Analyze` on a clean revision. Run `./scripts/package-release.ps1` once for that revision. The script compares the extracted files with the originals. Find the archive, checksums and revisions in build/dist. The ZIP is a distribution archive. Never use ZIP for a republic save.

Keep the test package separate. Exclude test DLLs, developer tools, consumer plugins and local settings. The content folder has no Steam account or published item ID. Use the assigned item metadata for distribution. Obtain approval for the final text and publication. Wait for the [game tests](release-0.6.1.md) before tagging.

## Publication checks

- The local folder 9100000037 is a private test item. Confirm the assigned Workshop ID and the Script tag before publication.
- After approval, publish the candidate revision and check anonymous access to every GitHub link.
- Obtain approval for the change note, Git tag and upload. Check the published manifest, tags and hashes after upload.
