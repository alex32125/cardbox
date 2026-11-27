#!/bin/sh
# Copies the built firmware and the browser emulator into dist/ (to hand over or load elsewhere).
set -e
R=/mnt/d/FM1/FM1-Firmware-VibeCoding-Template
cp "$R/build/firmware.fwsc" "$R/build/firmware.bin" "$R/dist/"
cd "$R/build/emu"
rm -f "$R/dist/cardbox-emulator.zip"
python3 -m zipfile -c "$R/dist/cardbox-emulator.zip" index.html worklet.js emu.wasm
ls -la "$R/dist"
