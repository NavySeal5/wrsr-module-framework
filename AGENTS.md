# Working on Modular Building Framework

Use ASD STE 100. Read the local WRSR modding guidelines before changes to the game plugin. On the development machine, the file is at `$HOME/.codex/WRSR-MODDING-GUIDELINES.md`.

- Read [Progress](docs/progress.md) and [Build instructions](BUILDING.md). Run `./scripts/verify.ps1` from this repository. Record the actual commands and results. Distinguish offline checks, SDK checks and in-game verification.
- Keep public declarations in `include/mbf`. Keep core C++20 logic independent of the loader, game state and dependent plugins. Use fixed-width fields in the C interface. Do not send C++ objects, exceptions or allocation ownership across DLL boundaries.
- Update the public header and CMake version together. Check the consumer after interface changes. Record the revisions of both repositories and the test result.
- Agents cannot start the game. The owner runs tests in disposable republics. Document pending native checks. Use no player data in fixtures.
- After each new game plugin DLL build, check whether the game is running. If the game is closed, try to install the verified DLL automatically. Preserve the installed settings and verify the installed hash. If the game is running, leave the installation unchanged and report the pending update.
- Do not make DLL backups. If you need an earlier version, rebuild and verify the DLL from that source revision.
- Keep development private. Obtain explicit owner authorization before publication. Review checkpoints allow independent work to continue.
- Update the progress log when a task changes the interface, verification status, unresolved issues or next action.
