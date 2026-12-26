<p align="center"><img src=".github/dolphin-pogue.svg" width="128" alt=""></p>

<h1 align="center">dolphin-pogue</h1>

<p align="center"><i>GameCube and Wii games for Pogue.</i></p>

Runs GameCube and Wii games for [Pogue](https://github.com/geoffwoollams/pogue). It is [Dolphin](https://dolphin-emu.org) without its
interface: no library, menus or settings windows, and no online services. The game opens in a window of its own, with its own name,
and the program ends when the game does.

It is for 64-bit Linux (glibc 2.35 or later), on x86-64. It needs a graphics card with Vulkan or OpenGL, and
no files from a console.

## Using it

```
dolphin-pogue launch "My Game.rvz" --set resolution=2
```

It plays disc images (`.iso`, `.gcm`, `.rvz`, `.wia`, `.wbfs`, `.ciso`, `.gcz`), `.wad` and `.dol` files, and finds the other discs of a game by
itself when they are beside the first. `dolphin-pogue` alone lists the commands and options, and `dolphin-pogue settings` the settings.

The menu (save and load state, change disc, Wii controller, volume, screenshot, quit) opens with View+B on a controller or Shift+Esc. F11
or Alt+Enter goes in and out of full screen.

Wii games are played with an ordinary controller, with the mouse as the pointer if you like. Which Wii controller is
connected depends on the game, and can be changed in the menu.

GameCube games with a LAN mode, such as Mario Kart: Double Dash!!, Kirby Air Ride and 1080° Avalanche, work between computers on a local network or over
a VPN such as Tailscale: start the game on each, and choose its LAN mode. A firewall has to let UDP ports 47700 to 47707 through.

Memory cards, saves, states and `log.txt` live in `~/.local/share/pogue/runnerdata/dolphin-pogue/`. Nothing is ever written beside a game.

## Licences

dolphin-pogue's own work is under the GNU General Public License 3.0 or later ([LICENSE](LICENSE)). Dolphin is under version 2.0 or later. A release
has the licences of everything in it in `THIRD-PARTY`, and the source beside it.

One term is added under section 7(b) of the GPL 3: the attribution **"Based on dolphin-pogue by Geoff Woollams,
https://github.com/geoffwoollams/dolphin-pogue"** must be kept in every copy, modified version and work based on it. [NOTICE](NOTICE)
says where. It is for dolphin-pogue's own work, not Dolphin's.

The source of what it is made from is in `upstream/`, each part under its own licence and without the files that aren't needed. The changes to it are in
`patches/`, and Dolphin's settings for games (`Data/Sys/GameSettings`) are without their cheats.

There are no games here. Nintendo GameCube and Wii are trademarks of Nintendo, which has no part in this project.
