#!/bin/sh
# Runs inside the ps3dev container: rebuild the PPU runtime from a 2020
# PSL1GHT commit (reported to start under PS3HEN), then build the game.
set -e
git clone -q https://github.com/ps3dev/PSL1GHT.git /tmp/psl1ght
cd /tmp/psl1ght
git checkout -q 6e565a7
make -C ppu
make -C ppu install
cp -r /src /tmp/game
cd /tmp/game
rm -rf build *.pkg *.elf *.self
make pkg VERBOSE=1
cp game.gnpdrm.pkg /src/hen-compat.pkg 2>/dev/null || cp stickarena.gnpdrm.pkg /src/hen-compat.pkg
