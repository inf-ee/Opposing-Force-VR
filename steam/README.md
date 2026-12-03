# Steam build

Scripts for uploading the game to Steam with SteamPipe.

**The Steam app does not exist yet.** The app and depot IDs in `app_build_ofvr.vdf` are `TODO_*` placeholders: fill them
in (and rename the file to `app_build_<app id>.vdf`) once the app is set up in Steamworks. The store and library art is
not made yet either.

The Steam version is standalone: Steam installs a complete Half-Life folder (engine, `valve`, `gearbox`) with the mod
in `ofvr` next to it, and starts it with `-game ofvr`. Nothing is installed into the player's own Half-Life.

## Depots

| Depot | OS | Contents |
|---|---|---|
| `TODO_DEPOT_COMMON` | all | the game folders: `valve`, `valve_hd`, `gearbox`, `gearbox_hd`, `ofvr`, `ofvr_hd`, `platform` |
| `TODO_DEPOT_LINUX` | Linux | the files in the Half-Life folder itself (`hl_linux`, `hl.sh`, `hw.so`, `libopenvr_api.so`, ...), every `.so` and the Linux fonts |
| `TODO_DEPOT_WINDOWS` | Windows | the files in the Half-Life folder itself (`hl.exe`, `hw.dll`, `openvr_api.dll`, `EasyHook32.dll`, ...), every `.dll` and `.exe` |

This follows Valve's own split for Half-Life: game content shared, engine binaries per OS. The rules are the
`PLATFORM` and `DROP` lists at the top of `stage.py`. Never shipped: macOS libraries (`.dylib`), saves, configs
(`config.cfg`, `hl.conf`, `video.cfg`, ...), the engine's compiled `*.res.i` files and `steam_appid.txt`. The one in
`valve/` holds Half-Life's app ID (70); Steam passes the right one when it starts the game.

## Making a build

1. Prepare a Windows and a Linux Half-Life folder with Opposing Force (copies outside Steam are fine) and run the
   installer of the release on both, so `ofvr` holds that build and the fixed maps. The installer puts only the
   libraries of the folder's platform in `ofvr`.
2. Stage the depots (on Linux, so the executable bits of `hl_linux` and `hl.sh` survive):
   ```
   python3 steam/stage.py common  <Windows or Linux Half-Life folder>
   python3 steam/stage.py windows <Windows Half-Life folder>
   python3 steam/stage.py linux   <Linux Half-Life folder>
   ```
   The shared depot is the same from either folder. After a Half-Life update, stage it from both once and compare:
   a new kind of platform file would land in the shared depot without a warning.
3. Upload, with the release tag as the build description:
   ```
   steamcmd +login <account> +run_app_build -desc "v1.2.0" <repo>/steam/app_build_ofvr.vdf +quit
   ```
   Upload all three depots every time; SteamPipe only sends what changed. The build is not set live.
4. In Steamworks (SteamPipe > Builds), set the build live on a test branch, test it, then set it live on `default`.

`steam/content/` (staged files) and `steam/output/` (SteamPipe logs and cache) are not tracked.

## Launch options

| OS | Executable | Arguments |
|---|---|---|
| Windows | `hl.exe` | `-game ofvr -steam -gl -window` |
| Linux | `hl.sh` | `-game ofvr -steam -gl -window` |

`-gl` and `-window` override the saved video settings, which on Windows are shared with every GoldSrc game: the mod
can't run with the software renderer, and a fullscreen game can hide startup errors and minimize when it loses focus.
