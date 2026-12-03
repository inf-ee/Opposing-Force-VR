#!/usr/bin/env python3
"""Stage one SteamPipe depot from a Half-Life folder with the mod installed.

Usage:
  python3 stage.py common  <Windows or Linux Half-Life folder>  -> steam/content/common  (shared depot)
  python3 stage.py windows <Windows Half-Life folder>           -> steam/content/windows (Windows depot)
  python3 stage.py linux   <Linux Half-Life folder>             -> steam/content/linux   (Linux depot)

The folder must be a Half-Life (25th anniversary) install with Opposing Force, on which ofvr-install has been run.
The split is a fixed list:
- windows: the files in the Half-Life folder itself, and the .dll and .exe files in the game folders;
- linux: the files in the Half-Life folder itself, and the .so files and Linux fonts in the game folders;
- common: everything else in the game folders, the same from either install.
macOS libraries (.dylib) and player data (saves, configs, caches) are left out.
Upload on Linux: the executable bits of hl_linux and hl.sh must survive.
"""

import fnmatch
import shutil
import sys
from pathlib import Path

# Game folders to ship. Every other top-level folder is skipped (redist/ only holds unused leftovers).
GAME_DIRS = ["valve", "valve_hd", "gearbox", "gearbox_hd", "ofvr", "ofvr_hd", "platform"]
MOD_DIRS = ["ofvr", "ofvr_hd"]

# Platform files in the game folders (paths relative to the Half-Life folder). Top-level files are always platform files.
PLATFORM = {
    "windows": ["*.dll", "*.exe"],
    "linux": ["*.so", "*.so.*", "platform/resource/linux_fonts/*"],
}

# Not shipped at all: no macOS version.
DROP = ["*.dylib"]

# Top-level files not to ship. hl.conf holds the player's video settings on Linux.
ROOT_EXCLUDE = ["steam_appid.txt", "hl.conf", "hlds*", "*.log", "*.pdb"]

# Files and folders not to ship, anywhere below the game folders (matched against the name).
EXCLUDE = [
    "steam_appid.txt",  # valve/ has one with Half-Life's app ID (70)
    "SAVE",
    "logs",
    "config.cfg",
    "video.cfg",
    "voice_ban.dt",
    "custom.hpk",
    "InGameDialogConfig.vdf",
    "ServerBrowser.vdf",
    "steam_autocloud.vdf",
    "*.log",
    "*.pdb",
    "*.res.i",
]

# Created by the engine in the mod folders on first run; the originals live in gearbox.
MOD_EXCLUDE = ["user.scr", "settings.scr", "skill.cfg"]

REQUIRED = {
    "common": ["gearbox/liblist.gam", "gearbox/maps/of0a0.bsp", "ofvr/liblist.gam", "ofvr/maps/of0a0.bsp"],
    "windows": ["hl.exe", "hw.dll", "openvr_api.dll", "EasyHook32.dll", "ofvr/dlls/hl.dll", "ofvr/cl_dlls/client.dll"],
    "linux": ["hl_linux", "hl.sh", "hw.so", "libopenvr_api.so", "ofvr/dlls/hl.so", "ofvr/cl_dlls/client.so"],
}


def matches(name, patterns):
    return any(fnmatch.fnmatch(name.lower(), p.lower()) for p in patterns)


def collect(src):
    """Relative path -> source file, for everything to ship from one Half-Life folder."""
    files = {}
    for entry in sorted(src.iterdir()):
        if entry.is_file() and not matches(entry.name, ROOT_EXCLUDE):
            files[entry.name] = entry
        elif entry.is_dir() and entry.name in GAME_DIRS:
            extra = MOD_EXCLUDE if entry.name in MOD_DIRS else []
            stack = [entry]
            while stack:
                folder = stack.pop()
                for child in folder.iterdir():
                    if matches(child.name, EXCLUDE) or (folder == entry and child.name in extra):
                        continue
                    if child.is_dir():
                        stack.append(child)
                    elif child.is_file():
                        files[child.relative_to(src).as_posix()] = child
    return files


def depot_of(rel):
    """'windows', 'linux', 'common', or None (not shipped) for a path relative to the Half-Life folder."""
    if matches(rel, DROP):
        return None
    if "/" not in rel:
        return "top"
    for depot, patterns in PLATFORM.items():
        if matches(rel, patterns):
            return depot
    return "common"


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in REQUIRED:
        sys.exit(__doc__)
    depot, src = sys.argv[1], Path(sys.argv[2])
    missing = [r for r in REQUIRED[depot] if not (src / r).exists()]
    if missing:
        sys.exit(f"{src} is not a Half-Life folder with the mod installed for '{depot}', missing: {', '.join(missing)}")

    wanted = {depot} | ({"top"} if depot != "common" else set())
    files = {rel: p for rel, p in collect(src).items() if depot_of(rel) in wanted}

    dst = Path(__file__).resolve().parent / "content" / depot
    if dst.exists():
        shutil.rmtree(dst)
    dst.mkdir(parents=True)
    for rel, path in files.items():
        target = dst / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
    size = sum(p.stat().st_size for p in files.values())
    print(f"{depot:8} {len(files):6} files {size / 2**20:7.0f} MB in {dst}")


if __name__ == "__main__":
    main()
