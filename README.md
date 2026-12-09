# Urban Assault: Coop Edition

A cooperative campaign for **Urban Assault**, built on **OpenUA** (UA_source by Marisa-Chan and contributors).
2 to 4 players command **the same Host Station** through the whole campaign, including the
Metropolis Dawn unreleased maps (Ghorkov and Taerkasten).

It installs as a mod on top of the **OpenUA Standalone Package** and does not change any of the package's files.

![Three players in a battle, a copilot's tank with its name](https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/01_battle_copilots.jpg)

<img src="https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/02_main_menu.jpg" width="49%"> <img src="https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/03_lobby_4_players.jpg" width="49%">

<img src="https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/04_map_4_players_ping.jpg" width="49%"> <img src="https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/06_reforged_night_city.jpg" width="49%">

Classic, Remastered and Reforged (Options → Style), the same view:

![Classic, Remastered and Reforged by day](https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/05_styles_day.jpg)

HD unit models of the Reforged style (from UA Reforged by Amelia Aura), next to the 1998 ones:

![Ghargoil: 1998 and HD](https://github.com/Lukimator/UA-Coop-Edition/releases/download/screenshots/07_hd_model_ghargoil.jpg)

---

## Installation

1. Get the **OpenUA Standalone Package** (full game) and unzip it anywhere.
2. Unzip this mod into the package folder, so that you end up with `<game>\mods\coop\UA_coop.exe`.
3. Start **`mods\coop\UA_coop.exe`** (double-click, or make a shortcut to it).

   Don't start the game with the package's own `UA_source.exe`. That is the original OpenUA, without coop,
   even if you give it `-mod coop`.

What the mod does to your installation:

- Everything lives in `mods\coop\`. 
- The mod keeps its own profiles, settings and logs (`mods\coop\SAVE`, `ENV`, `Ghorsave`, `Taersave`, ...).
- To uninstall, delete `mods\coop`.

### Linux

1. Unzip the same **OpenUA Standalone Package** anywhere (its game data works on Linux too, only its `.exe`
   and `.dll` files are not used).
2. Unpack `UA-Coop-Edition-<version>-linux.tar.gz` into the package folder, so that you end up with
   `<game>/mods/coop/UA_coop`.
3. Start **`mods/coop/UA_coop`** (double-click, or `./UA_coop` from a terminal in that folder).

It needs a 64-bit distribution as new as Ubuntu 22.04 / Linux Mint 21 / Debian 12 or newer, and working
OpenGL drivers. The libraries it needs come with it (`mods/coop/lib`), and the system's own graphics, sound
and display libraries are used. Linux and Windows players can play together.

## Playing coop

- Main menu → **Coop Campaign**. The host creates the session and the others join over LAN or by IP.
- The host picks the mission on the campaign map, and everyone sees the same map, pointers and names.
  Briefing and videos play for everyone.
- Everyone shares **one Host Station**: same energy, same units, same buildings. Anyone can give any order,
  build, create units and move the station.
- Each player can **drive any free unit**, including the station's guns. You can't jump into a unit another
  player is driving, and "next unit" skips them.
- **Progress is saved in the host's profile**: missions won, technology, unlocked units, buddies and gate capacity.
- End of mission, **Restart** and **pause** are shared. Station messages (text and voice) reach everyone.
- Players can **join a mission already in progress** and **rejoin after a disconnection**, keeping their name,
  slot and the unit they were driving.
- **Metropolis Dawn:** when you win the last mission of a campaign you get *NEW CAMPAIGN UNLOCKED* and continue
  with the next one (Resistance → Ghorkov → Taerkasten) without leaving the session. One commander profile for
  all three, and you can go back to earlier campaigns from the map. Already played the game and want to skip
  ahead? Press **Ctrl+Shift+U** on the campaign map: after asking, it opens Ghorkov and Taerkasten for your
  profile right away, and the **Campaign: x** button (bottom left) switches between them.
- **Player colours:** host cyan, 2nd orange, 3rd green, 4th magenta. Each player's unit gets a marker and name in
  3D, corners and name on the map, and a blinking mark in the Squadron Manager.
- **Ping:** middle-click on the map to mark a place for the others: a mark in your colour on everyone's map for
  a few seconds, with a sound.
- **No friendly fire** between units driven by players, unless the host turns it on in the lobby.

### Lobby options (host)

- **Difficulty: Easy / Normal / Hard.** Changes the enemy stations' energy recharge and how their AI behaves
  (time between attacks, size of defence forces).
- **Station: Teleports / Flies.** Teleports is the original behaviour. With Flies the station flies to the
  chosen sector like the AI stations do. Flying is free by default, and the teleport energy stays as a reserve.
- **Flying with an energy cost.** The host can open `mods\coop\ENV\coop_station.txt` and change the second
  line, `fly_energy = 0`. With a number there, the station spends that much reserve energy for every sector
  it flies. If the reserve runs out it keeps going at half speed until it arrives, and a new flight only
  starts at full speed when the reserve can pay for one sector. A one-sector teleport costs about 6250, so
  1000 or 2000 is a small toll and 6000 makes flying cost about the same as teleporting.
- **Turning the station with the arrows.** In the same file, the third line `turn_station = 0` changed to
  `turn_station = 1` makes left/right inside your Host Station turn the station itself instead of only the view,
  also while it flies with *Flies* (it keeps flying to where you sent it, facing where you turned it). Only the host turns it, or you when playing alone: a copilot inside the station keeps
  turning just their own view, so two players never fight over it. It is read when the game starts.
- **Friendly fire: Off / On.** With *On*, shots from one player damage the units the other players drive.
  The rest of your units never hurt each other, as in the original game.
- Enemy forces scale with the number of players.

### Enemy AI (coop games only)

With two or more players the original AI was too easy, so in coop games it gets a few upgrades:

- **Aggro:** a unit that gets hit, and its whole squad, turn on whoever is damaging them. Guns and flak switch to
  whoever is attacking them or their station.
- **Enemy stations defend themselves** with a separate force against each group attacking them.
- Better avoidance of buildings for tanks, planes, helicopters and UFOs.
- Machine guns no longer hit through buildings.

### Internet

- The host uses **UDP port 61234** (`net.port` in `NUCLEUS.INI`). The game tries to open it on your router
  by itself (UPnP). If it can't, forward UDP 61234 to the host's PC by hand. Windows Firewall may ask the
  first time: allow it.
- The lobby shows the host's public IP and port (click to copy).
- If others won't be able to reach you (CGNAT, no UPnP), the lobby warns you. A VPN such as Radmin VPN,
  Tailscale or ZeroTier works as a fallback: join using the host's VPN IP.

### Fair play

Everyone must run the **same version of the mod**, and, as in the original game, the scripts
(`DATA\SCRIPTS\*.scr`) are checked: if anyone's files differ, the game tells you.

## Style: Classic, Remastered or Reforged (Options → Style)

- **Classic** keeps the original look.
- **Remastered**: HD textures (×4) and skies, a redrawn HUD, map, radar and Squadron Manager at native
  resolution, HD menus, briefing, a new debriefing, new explosions, scalable interface.
- **Reforged**: Remastered plus the look of **UA Reforged** (see Credits): its HD unit models (PBR), sky
  panoramas, atmosphere (haze and fog to the sky's colour, colour grade, lit windows at night), detailed
  ground, and its effects (muzzle flashes, tracers, missile smoke trails, glow and new fire / smoke / debris /
  flash / energy sprites). Its art comes in its own file, `DATA/REFORGED.pak` (CC BY-NC 4.0, about 720 MB),
  not in the zip: choosing Reforged downloads it from the GitHub Release and restarts the game. A newer pack is
  offered on the main menu.

The style is only visual. It doesn't affect the network, and each player can pick their own.

## Updates

From version 460 on, the game looks for a new version on the GitHub Releases when it starts and offers it on
the main menu. It downloads and installs it by itself (your profiles and settings are kept). Without internet
nothing happens. On Linux this works from version 1.0 on. Older Linux versions need the new package
downloaded once by hand.

## New options

- **Interface size** and **Energy bar size** (Auto, 100 to 250 %).
- **VSync** and **Max FPS** (Auto = your monitor's refresh rate).
- **Horizon Depth:** Min / x1 (original) / x1.5 / x2. x1.5 and x2 are Remastered only and never in normal
  multiplayer.
- **Intro video** on/off, **invert vertical axis**, **FPS counter** with F11.

## Changes that also apply outside coop

Most of the mod only does something in coop games, but these apply to every game, single player included:

- The game speed no longer depends on the frame rate (gun reload, dodging and braking behave the same at any FPS).
- **Rock sled** damages in every direction up to its range (the original only checked its own
  sector and one neighbour).
- Shots at big stations (like the Mykonian one) now also hit when the station's model overlaps a neighbouring
  sector.
- Sectors are handed over correctly when two stations of the same faction die one right after the other.
- Wider field of view to the sides on ultrawide screens, and menus keep 4:3 instead of stretching.
- Correct Windows DPI scaling, starting without an audio device, starting with a missing profile.
- Profile names that Windows would alter (ending in a dot or a space, `CON`, `NUL`, ...) are refused.
- Many crash fixes found with sanitizers.

## Known issues

- In Classic, some terrain very close to the camera can flicker. 
- Short stutters on the host have been reported a couple of times when units die. Not reproduced yet.
- Texts added by the mod are English only (the language button was removed).

## Reporting bugs

Open an issue on GitHub and attach the logs from `mods\coop\ENV\`: `ypa_log.txt` and the `logs\` folder
(the host also keeps the copilots' logs for each mission).

## Building

Windows, MSYS2 UCRT64: gcc, CMake, Ninja, SDL2 (+ image, net, ttf), OpenAL, FFmpeg, Lua, libcurl, miniupnpc.
Linux: the same libraries (`-dev` packages); `linux/Dockerfile` and `linux/build_in_docker.sh` build the
Linux package in an Ubuntu 22.04 container.

```
mkdir build && cd build
cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo ../src
ninja
```

## Credits and licence

- Based on **OpenUA / UA_source** by Marisa-Chan and contributors: https://github.com/Marisa-Chan/UA_source
- This mod is licensed under the **GNU GPL v2**, like OpenUA.
- The Reforged style (HD unit models and their PBR renderer, sky panoramas, atmosphere, ground, lit windows,
  muzzle flashes, tracers, missile trails, glow and the fire / smoke / debris / flash / energy sprites) is ported
  from **UA Reforged** by Amelia Aura (https://github.com/ameliaaura/uareforged, GPL v2). Its art in
  `DATA/REFORGED.pak` (models, maps, textures, skies, ground) comes from the UA Reforged pack, licensed
  **CC BY-NC 4.0** (https://creativecommons.org/licenses/by-nc/4.0/): models and their maps as they are, the
  effect textures renamed, the skies converted to WebP and the ground detail converted to lossless WebP with
  class masks made from the 1998 ground art. Not for sale.
- Urban Assault © Terratools / Microsoft. **No original game files are included**, so you need the OpenUA
  Standalone Package.
- The code of this mod was written with an AI assistant, directed and tested by
  me in real games and with automated runs of the whole campaign.
