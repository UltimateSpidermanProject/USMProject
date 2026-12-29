# Contributing to USMProject

Use the issue forms to report a problem or suggest a change. A useful report includes the edition, build, Windows version, graphics card, exact steps, and what you expected to see. Mention which mods were enabled and whether you can reproduce the problem without them.

## Working on a change

Start from the current default branch. The same source tree builds Original and Remaster. Keep unrelated changes separate and describe how to reproduce the problem before and after your change.

- Use C++17 in the engine. Keep the engine independent of Windows APIs.
- For shared changes, test both editions. `USMProject/remaster_files.txt` lists Remaster-specific sources.
- Record the basis for a behavior change. Use `VERIFIED` for observed behavior, `INFERENCE` for a deduction, `UNKNOWN` for an unresolved detail, and `NATIVE` for a new implementation choice.
- Keep the interface translations and persistent mod IDs compatible with existing installations.
- When changing the site, check the homepage, comparison slider and [modding wiki](docs/modding/README.md) at desktop and phone widths.

## Files to keep private

Keep the original game and extracted content, executable files, third-party decompilations, save files, memory dumps, private paths, access tokens and build output out of the source tree. Use self-made examples for tests. Use JPEG screenshots of your own gameplay in `docs/media/screenshots/`. Keep full recordings out of the source archive. See [third-party notices](THIRD_PARTY_NOTICES.md).

## Rights and provenance

Submit only material you are authorized to contribute. Original contributions use the [project license](LICENSE). Work on a separately licensed component, such as the [MIT mod manager](modtool/LICENSE), must retain the applicable terms. Identify dependencies, their licenses and any attribution requirements in your change.

Describe observable behavior with your own words and synthetic tests. Cite format research and document how it was obtained. Keep external implementation text and disassembly out of code, tests and documentation. Read the [distribution notes](docs/LICENSING.md) before preparing a package.

## Before submitting

```sh
python scripts/check_repo.py
python scripts/check_pages.py
bash scripts/build.sh tests
```

On Windows, run `BUILD.bat all`, then `scripts\test.ps1` and `modtool\build.ps1 -Test` from PowerShell. Include the test results and mention anything you could not check. Use a local installation of the game for tests that need its data.
