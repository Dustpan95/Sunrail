#!/bin/sh
# Run from the repository root after installing the cores in the workflow.
set -eu
case "$1" in
  wroom) board=esp32:esp32:esp32 ;;
  waveshare) board=esp32:esp32:esp32c6:CDCOnBoot=cdc ;;
  pico2w) board=rp2040:rp2040:rpipico2w ;;
  *) exit 2 ;;
esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp -r bench/FieldBench "$work/"
cp include/Protocol.h include/Registers.h "$work/FieldBench/"
arduino-cli compile --fqbn "$board" --output-dir "$PWD/dist/$1" "$work/FieldBench"
