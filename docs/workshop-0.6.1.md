# Module Framework 0.6.1 (private draft)

## Workshop description draft

Choose equipment for individual buildings. Compare modules in the Module Library before you build. Open **Modules** in a completed building to change its equipment.

- Check available space, requirements and costs.
- Install or replace equipment. With maintenance on, a construction office can do the work.
- Add connections where the building supports them.
- Check how much waste a removal will produce.

Install TesmioLoader API 4 separately. Enable Vanilla UI Extender 1.21 or later for the panel and Library. Subscribe to Module Framework and a compatible mod that supplies equipment. Restart the launcher and enable the plugins.

Use game version 1.2.0.9. Module Framework finds packages automatically. Restart the game after package changes. Keep a copy of your settings before updates.

**Turn off ZIP compression for saves and autosaves.** ZIP archives omit module data. Back up the entire save folder before an update.

The item includes source.zip, INSTALL.txt and LICENSE. Module Framework uses GNU GPL version 3 only. See INSTALL.txt for build and removal instructions.

## Change note draft

This build includes the Module Library, installation orders, equipment replacement, connection modules, removal waste and folder save support.

## Private preparation

Run `./scripts/verify.ps1` and `./scripts/verify.ps1 -Preset Release -Full -Analyze` on a clean revision. Run `./scripts/package-release.ps1` once for that revision. The script compares the extracted files with the originals. Find the archive, checksums and revisions in build/dist. The ZIP is a distribution archive. Never use ZIP for a republic save.

Keep the test package separate. Exclude test DLLs, developer tools, consumer plugins and local settings. The content folder has no Steam account or published item ID. Use the assigned item metadata for distribution. Obtain approval for the final text and publication. Wait for the [game tests](release-0.6.1.md) before tagging.

## Publication checks

- The local folder 9100000037 is a private test item. Confirm the assigned Workshop ID and the Script tag before publication.
- Add a link to the public source revision after approval. Check anonymous access to the exact source.
- Obtain approval for the change note, Git tag and upload. Check the published manifest, tags and hashes after upload.