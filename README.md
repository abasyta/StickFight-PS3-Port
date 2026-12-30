# STICK ARENA: PS3 EDITION

4-fighter stickman arena brawler for PS3 (CFW), written in C with PSL1GHT.
Original code, art and stages.

## Menu
The game opens in a small room with three cardboard boxes: PLAY, OPTIONS and
EXIT. Walk, jump into a box and it closes over you; Circle pops you out again.
Start pauses a match.

## Controls
- Left stick / D-pad: move
- Right stick (or left stick / D-pad): aim in any direction
- Down / L2: duck under bullets; in the air, tuck your legs
- Guns kick you backwards: shoot downwards to fly
- Cross / L1: jump (hold for higher)
- Square / R1: punch, or shoot when holding a gun
- Circle: dash kick
- Triangle: throw your weapon
- Jump again next to any wall, platform or crate to climb it
- Select: skip to the next stage

In the lobby each of players 2-4 is set to Human or Bot. A Human seat with no
controller is played by the computer until one is connected.
Weapons drop from the sky, random each time: pistol, shotgun, rocket, SMG,
grenades, snake gun, sword, spear, black hole, minigun, sniper, laser,
bouncer, hammer and the big snake (it hunts you until you shoot it dead). Getting hit knocks yours
out of your hand. Last one standing wins the round.

## Stages

Frozen lake, warehouse (TNT and pushable crates), spikes, rope bridge, giant
spiked ball (get into a hole and hold Down), forest hills, rooftops, snake pit,
bowl arena, crushers, factory, old temple, rising lava, desert (blasts dig
craters), cave (falling stalactites), pirate ship (rolling deck), mushrooms.

The lettering is the game's own, drawn by tools/gen_font.py. Stages come in a new order every match.

## Build
GitHub Actions builds the PKG on every push to `main` (Releases page).
Install `StickArena-buildN.pkg` from USB; `-HEN-alt.pkg` is a second
runtime for consoles where the first one shows a black screen.

Sounds and music are synthesized by `tools/gen_audio.py` (output in `data/`).

Fonts in tools/fonts/ (Black Ops One, Cairo) are under the SIL Open Font License. Sound recordings: see tools/sfx/CREDITS.md.
