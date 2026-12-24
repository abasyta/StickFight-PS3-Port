# STICK ARENA: PS3 EDITION

4-fighter stickman arena brawler for PS3 (CFW), written in C with PSL1GHT.
Original code, art and stages.

## Controls
- Left stick / D-pad: move
- Right stick (or left stick / D-pad): aim in any direction
- Guns kick you backwards: shoot downwards to fly
- Cross / L1: jump (hold for higher)
- Square / R1: punch, or shoot when holding a gun
- Circle: dash kick
- Triangle: throw your weapon
- Falling past a ledge: you grab it; Cross climbs, down lets go
- Select: skip to the next stage
- PS button > Quit Game: exit

Up to 4 controllers. Any fighter without one is played by the computer.
Guns drop from the sky; getting hit knocks yours out of your hand.
Last one standing wins the round.

## Build
GitHub Actions builds the PKG on every push to `main` (Releases page).
Install the `*-CFW.pkg` file from USB.

Sounds and music are synthesized by `tools/gen_audio.py` (output in `data/`).
