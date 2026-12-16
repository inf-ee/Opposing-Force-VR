<p align="center">
  <b>Play Half-Life: Opposing Force in virtual reality as Adrian Shephard.</b><br>
  A free community VR mod based on Max Makes Mods' <a href="https://github.com/maxmakesmods/Half-Life-VR">Half-Life: VR Mod</a>, and the sibling of <a href="https://github.com/inf-ee/Blue-Shift-VR">Blue Shift VR</a>.
</p>

<p align="center">
  <a href="https://github.com/inf-ee/Opposing-Force-VR/releases/latest"><img src="https://img.shields.io/github/v/release/inf-ee/Opposing-Force-VR?label=download&style=for-the-badge&color=5caaff" alt="Latest release"></a>
  <a href="https://github.com/inf-ee/Opposing-Force-VR/releases"><img src="https://img.shields.io/github/downloads/inf-ee/Opposing-Force-VR/total?style=for-the-badge&color=2a2c40" alt="Downloads"></a>
  <img src="https://img.shields.io/badge/status-alpha-red?style=for-the-badge" alt="Status: alpha">
  <img src="https://img.shields.io/badge/SteamVR-OpenVR-2a2c40?style=for-the-badge" alt="SteamVR">
</p>

<p align="center">
  <a href="#installation">Installation</a> ·
  <a href="#features">Features</a> ·
  <a href="#status">Status</a> ·
  <a href="#known-issues">Known issues</a> ·
  <a href="#credits">Credits</a> ·
  <a href="#development">Development</a>
</p>

This is a free, non-commercial community project. It is not affiliated with, endorsed by, or supported by Valve Corporation or Gearbox Software. Playing it requires owning [Half-Life](https://store.steampowered.com/app/70/HalfLife/) and [Half-Life: Opposing Force](https://store.steampowered.com/app/50/HalfLife_Opposing_Force/) on Steam. Half-Life and Opposing Force are trademarks of Valve Corporation.

# Features

- **The whole Opposing Force campaign in VR** with motion-controlled weapons, including Opposing Force's own arsenal.
- **Weapon wheel** for picking weapons with your controller.
- **The game's own menu in VR.** It floats in front of you over the paused game, and you point at it with your controller. No need to take the headset off.
- **VR Options** inside that menu: hands, movement and comfort, body and height, gameplay, HUD and menu.
- **Sniper scope** with a live view shared by both eyes. Secondary fire switches between two magnifications. Under **VR Options → Gameplay**, you can limit the scope's resolution (default 1024 px) or turn the scope off. The scope replaces the laser dot on this weapon while enabled.
- **Health and ammo on your controllers.**
- **SD and HD weapon models**, following the game's own HD models option.
- **One-click installer** that finds Steam and your games and sets everything up.

# Status

Alpha. The VR code is ported from Blue Shift VR, which in turn ported it from Half-Life: VR Mod onto the latest SDK. The Opposing Force weapons, allies and maps are new to VR and have had little testing. For what's not ported from Half-Life: VR Mod, see [Differences](#differences-from-half-life-vr-mod).

## Differences from Half-Life: VR Mod

- Runs on the Half-Life 25th Anniversary Update engine and the latest community SDK instead of the legacy SDK.
- Original content only, no new NPC models or voice lines.
- Upscaled textures are not shipped with this mod.
- FMOD sound engine is not ported.
- Speech recognition is not ported.
- Steam API and achievements are not ported.
- The VR configuration tool is not ported. Settings are in the in-game VR Options instead.
- Configuration changes are:
  - Immersive ladders are disabled by default.
  - Default movement direction is HMD.
  - Autocrouch is disabled by default.
  - Aim laser is enabled by default.
  - World scale is 0.97 instead of 1.

# Known issues

## In this mod

- Opposing Force weapons have no VR-specific models yet: they use the flat-screen models, which sit oddly in the hand, and their shots and effects may start away from the visible muzzle.
- The Half-Life weapons still show Barney's hand and blue sleeve from Blue Shift VR instead of Shephard's.
- Grunt allies can't be told to follow or stop by touching their shoulder, and don't react to being held at gunpoint. Otis and the cleansuit scientists do.
- Linux support is experimental, see [Linux](#linux-experimental).

## Inherited from Half-Life: VR Mod

- Immersive ladders are hard to climb and properly dismount.
- The mod may crash on launch, during level transitions or at random, and may corrupt saves.
- No manual reload or two-hand weapon holding.
- Any other known issues of the original mod.

# Installation

1. Make sure you have [Half-Life](https://store.steampowered.com/app/70/HalfLife/) and [Half-Life: Opposing Force](https://store.steampowered.com/app/50/HalfLife_Opposing_Force/) installed on Steam. The mod runs on the Half-Life engine, so Steam lists it under Half-Life, which you need even if you only play Opposing Force.
2. Download the installer from the latest release on the [Releases](https://github.com/inf-ee/Opposing-Force-VR/releases) page: `ofvr-install-<version>.exe` for Windows, `ofvr-install-<version>-linux` for Linux.
3. Launch the installer. It looks for your Steam installations and installs the mod. On Linux, run it from a terminal, see below.
4. Restart the Steam client (tray icon right click → Exit Steam, or Steam → Exit in the top menu).
5. The mod appears in your Steam library as **Half-Life: VR Mod - Opposing Force**.

To update, run the installer of a newer release. It updates the installed mod in place; Steam can keep running.

## Linux (experimental)

The mod runs natively on Linux with SteamVR for Linux. Reports from different setups are welcome.

Requirements:

- **SteamVR** for Linux.
- **Half-Life running natively** (the default). If you force Proton on Half-Life instead, the installer installs the Windows version of the mod, which then runs under Proton.
- **32-bit OpenGL drivers**, normally installed together with Steam.

Running the installer: browsers don't keep the executable flag of downloads, so set it first. In a terminal, in the folder you downloaded it to:

```
chmod +x ofvr-install-<version>-linux
./ofvr-install-<version>-linux
```

Known issues on Linux:

- On Wayland, pointing at the in-game menu only works while the desktop mouse cursor is over the game window.
- Changing the HD models option (Options → Advanced) during a game crashes the game.

# Credits

## Half-Life: VR Mod

The VR code in this mod (`dlls/vr`, `cl_dll/vr`, `game_shared/vr` and the `BSVR` sections) and the VR assets the installer ships (controller bindings, HUD textures, skyboxes, the flashlight sprite and the train button sound) come from [Half-Life: VR Mod](https://github.com/maxmakesmods/Half-Life-VR), (c) 2017-2022 Max Makes Mods, reused with the authors' permission. Contributors to its repository:

- Max Makes Mods
- Devin (formicsapien)
- rorincloud
- Cyril Paulus

Thanks to the Half-Life: VR Mod supporters and beta testers listed in its [README](https://github.com/maxmakesmods/Half-Life-VR/blob/main/docs/README.md).

## Opposing Force Updated

This mod is built on the [Opposing Force Updated](https://github.com/twhl-community/halflife-op4-updated) SDK by the TWHL community. The Opposing Force game code there is a community reimplementation, not Gearbox or Valve source. The installer also ships its map entity fixes, fixed monster models and `skillopfor.cfg`. Thanks to everyone who contributed to it:

Sam Vanheer, JoelTroch, malortie, dtugend, Revenant100, LogicAndTrick, FreeSlave, Toodles2You, zpl-zak, edgarbarney, thefoofighter, Jengerer, Maxxiii, a1batross, anchurcn, DanielOaks, IntriguingTiles, johndrinkwater, MegaBrutal, suXinjke.

Special thanks: Valve Software, Gearbox Software, Alfred Reynolds, mikela-valve, the TWHL community.

## hl1_source_sdk

The VR Options dialog in the game's menu uses VGUI2 from [hl1_source_sdk](https://github.com/tmp64/hl1_source_sdk) by tmp64: parts of Valve's Source SDK 2013 ported to the Half-Life engine, based on Sam Vanheer's reverse engineering of the engine.

## Third-party code

Third-party code and licenses are listed in [THIRD_PARTY_LICENSES](THIRD_PARTY_LICENSES/README.md).

# Development

For building and installing follow the upstream [Opposing Force Updated](https://github.com/twhl-community/halflife-op4-updated#readme) documentation.

- **Windows:** `projects/vs2019/hldll.vcxproj` and `hl_cdll.vcxproj`.
- **Linux (32-bit, experimental):** `linux/build-steamrt.sh` builds `release/hl.so` and `release/client.so` in the Steam Runtime container (needs docker); this is how releases are built. A plain `cd linux && make` works for testing, but only on systems with the same or a newer glibc.
- **Installer:** see [installer/README.md](installer/README.md).
- **Steam:** see [steam/README.md](steam/README.md).
- **Releases:** pushing a `v*` tag runs [.github/workflows/release.yml](.github/workflows/release.yml), which builds both platforms and both installers and creates a draft release.
