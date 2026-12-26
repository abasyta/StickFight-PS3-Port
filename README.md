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

Any fighter without a controller is played by the computer.
Weapons drop from the sky, random each time: pistol, shotgun, rocket, SMG,
grenades, snake gun, sword, spear and black hole. Getting hit knocks yours
out of your hand. Last one standing wins the round.

## Stages
Ice, warehouse (stacked crates that fall and fly), spikes, chains, big ball
(get into a hole and hold Down), forest, crate towers, snake pit, arena,
crushers, factory, snake rain, rising lava.

## Build
GitHub Actions builds the PKG on every push to `main` (Releases page).
Install `StickArena-buildN.pkg` from USB; `-HEN-alt.pkg` is a second
runtime for consoles where the first one shows a black screen.

Sounds and music are synthesized by `tools/gen_audio.py` (output in `data/`).
