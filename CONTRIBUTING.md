# Contributing

Bug reports, fixes and reports from setups that haven't been tested yet (headsets, GPUs, Linux desktops) are all welcome.

## Reporting bugs

Check [Known issues](README.md#known-issues) first, then open an issue with the bug report form. It asks for the mod version, your setup and, for crashes, the console log.

## Building

See [Development](README.md#development) in the README.

## Code rules

This mod is built on the [Opposing Force Updated](https://github.com/twhl-community/halflife-op4-updated) SDK, and SDK updates are merged into it. A few rules keep those merges clean:

- **VR code goes in `cl_dll/vr`, `dlls/vr` and `game_shared/vr`.** Third-party code goes in `external/`, not in the `vr/` folders.
- **Changes to SDK files are wrapped in `// BSVR start` / `// BSVR end`.** Keep them small: an SDK file calls VR code through a one-line hook, such as `if (VRFoo()) return;`, with the original code left below it.
- **Never delete or rewrite original SDK code**, even dead or commented-out code. To disable it, comment out a single line with a `- original` note, or wrap a longer block in `#ifdef VR_SDK_ORIGINAL` ... `#endif` with the SDK text unchanged. `VR_SDK_ORIGINAL` is never defined.
- **Keep game-specific data out of the shared VR code** where you can. The `vr/` folders are shared with [Blue Shift VR](https://github.com/inf-ee/Blue-Shift-VR), and changes move between the two with `git cherry-pick`.
- **Never rename think, touch, use, blocked or move-done functions, or move them to another class.** Savegames store them by name, so old saves would break.
- **Format your changes** with `linux/format.sh` (needs clang-format 20 or newer). `linux/format.sh --check` only reports.
- **Check both platforms.** The Linux build doesn't compile `#ifdef _WIN32` code and the Windows build doesn't compile the Linux branches, so keep `#include` lines outside platform-specific blocks.

## Pull requests

Keep a pull request to one fix or feature, and describe how you tested it in game.

By contributing, you agree that your changes are distributed under this repository's [license](LICENSE).
