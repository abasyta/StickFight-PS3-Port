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
- Low ledges catch you when you fall; you climb quickly
- Select: skip to the next stage

Any fighter without a controller is played by the computer.
Weapons drop from the sky (pistol, shotgun, rocket, SMG, grenades, snake gun);
getting hit knocks yours out of your hand. Eight stages, including raining
snakes and rising lava. Last one standing wins the round.

## Build
GitHub Actions builds the PKG on every push to `main` (Releases page).
Install `StickArena-buildN.pkg` from USB; `-HEN-alt.pkg` is a second
runtime for consoles where the first one shows a black screen.

Sounds and music are synthesized by `tools/gen_audio.py` (output in `data/`).
