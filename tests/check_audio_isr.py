#!/usr/bin/env python3
"""Check actual linked ESP32-S3 firmware for flash calls in the I2S callback."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
objdump = Path.home() / ".platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-objdump"
images = [Path(argument) for argument in sys.argv[1:]] or [
    root / ".pio/build" / name / "firmware.elf" for name in ("release", "debug")
]


def inspect(image):
    symbols = {}
    table = subprocess.check_output([str(objdump), "-t", str(image)], text=True)
    for line in table.splitlines():
        match = re.match(r"^([0-9a-f]+)\s+\S+\s+F\s+(\S+)\s+([0-9a-f]+)\s+(.+)$", line)
        if match:
            address, section, size, name = match.groups()
            symbols[name] = (int(address, 16), section, int(size, 16))
    callback = next(name for name in symbols if name.startswith("_ZN19AudioOutputI2SClock4sent"))
    address, section, size = symbols[callback]
    assert section.startswith(".iram"), f"{image}: I2S callback is in {section}"
    timer = symbols["esp_timer_get_time"]
    assert timer[1].startswith(".iram"), f"{image}: ESP timer is not in internal RAM"
    code = subprocess.check_output([
        str(objdump), "-d", "-C", f"--start-address={address}",
        f"--stop-address={address + size}", str(image),
    ], text=True)
    registers, targets = {}, set()
    for line in code.splitlines():
        direct = re.search(r"\bcall(?:0|4|8|12)\s+([0-9a-f]+)\b", line)
        if direct:
            targets.add(int(direct[1], 16))
        literal = re.search(r"\bl32r\s+(a\d+),.*\(([0-9a-f]+)(?:\s+<.*>)?\)", line)
        if literal:
            registers[literal[1]] = int(literal[2], 16)
        indirect = re.search(r"\bcallx(?:0|4|8|12)\s+(a\d+)\b", line)
        if indirect:
            assert indirect[1] in registers, f"{image}: cannot resolve ISR indirect call: {line}"
            targets.add(registers[indirect[1]])
    for target in targets:
        matches = [(name, symbol[1]) for name, symbol in symbols.items() if symbol[0] == target]
        assert matches, f"{image}: unrecognized ISR call target {target:#x}"
        assert all(not section.startswith(".flash") for _, section in matches), (
            f"{image}: I2S callback calls flash code: {matches}"
        )
    assert timer[0] in targets, f"{image}: callback no longer calls the checked IRAM timer"
    print(f"ISR safety passed: {image.name} ({image.parent.name}), callback and all {len(targets)} call targets in IRAM/ROM.")


for image in images:
    inspect(image)
