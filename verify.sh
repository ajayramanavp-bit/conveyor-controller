#!/usr/bin/env bash
set -eo pipefail

cd "$(dirname "$0")"

echo "Building firmware..."
west build -b stm32f4_disco -d build .

echo "Starting Renode..."
timeout --kill-after=5s 90s \
"$HOME/renode_portable/renode" \
--disable-gui "$PWD/run.resc"

echo "Simulation completed"
cat build/uart.log

echo "Running automated tests..."
python3 tests/test_sortline.py
