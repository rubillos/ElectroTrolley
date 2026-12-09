#!/usr/bin/env python3
"""Exercise the actual Swift simulator model without launching a UI or playing sound."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="trolley-simulator-") as temporary:
    folder = Path(temporary)
    executable = folder / "simulator-checks"
    cpp = folder / "winter-bells-checks"
    fixture = folder / "winter-bells.txt"
    holiday_cpp = folder / "holiday-checks"
    holiday_fixture = folder / "holiday.txt"
    space_cpp = folder / "space-checks"
    space_fixture = folder / "space.txt"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"),
        str(root / "tests/space_checks.cpp"), "-o", str(space_cpp),
    ], check=True)
    subprocess.run([str(space_cpp), str(space_fixture)], check=True)
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"),
        str(root / "tests/holiday_checks.cpp"), "-o", str(holiday_cpp),
    ], check=True)
    subprocess.run([str(holiday_cpp), str(holiday_fixture)], check=True)
    passengers = folder / "passenger-checks"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"),
        str(root / "tests/passenger_checks.cpp"), "-o", str(passengers),
    ], check=True)
    subprocess.run([str(passengers)], check=True)
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"),
        str(root / "tests/winter_bells_checks.cpp"), "-o", str(cpp),
    ], check=True)
    subprocess.run([str(cpp), str(fixture)], check=True)
    environment = dict(os.environ, CLANG_MODULE_CACHE_PATH=str(folder / "modules"))
    subprocess.run([
        "swiftc", "-Xfrontend", "-disable-sandbox",
        str(root / "TrolleyApp/TrolleyApp/TrolleyProtocol.swift"),
        str(root / "TrolleySim/TrolleySim/TrolleySimulation.swift"),
        str(root / "TrolleySim/TrolleySim/HolidayAnimations.swift"),
        str(root / "TrolleySim/TrolleySim/SpaceAnimation.swift"),
        str(root / "tests/SimulatorChecks.swift"), "-o", str(executable),
    ], check=True, env=environment)
    catalog = folder / "catalog.json"
    subprocess.run([str(executable), str(catalog), str(fixture), str(holiday_fixture), str(space_fixture)], check=True)
    header = (root / "src/TrolleyProtocol.h").read_text()
    enum = re.search(r'enum ThemeType[^\{]*\{([^}]+)\}', header).group(1)
    theme_ids, identifier = {}, 0
    for name, explicit in re.findall(r'(Theme_\w+)(?:\s*=\s*(\d+))?', enum):
        identifier = int(explicit) if explicit else identifier + 1
        theme_ids[name] = identifier
    firmware = re.findall(r'\{(Theme_\w+), "([^"]+)"\}', header)
    expected = [{"id": str(theme_ids[identifier]), "name": name} for identifier, name in firmware]
    assert [theme["name"] for theme in expected] == sorted(theme["name"] for theme in expected)
    assert json.loads(catalog.read_text()) == expected, "Simulator catalog differs from firmware"

assets = root / "TrolleySim/TrolleySim"
assert (assets / "Assets.xcassets/Trolley.imageset/trolley.png").read_bytes() == (root / "graphics/trolley.png").read_bytes()
for audio in (assets / "Audio").iterdir():
    assert audio.read_bytes() == (root / "data" / audio.name).read_bytes(), audio.name
music = re.findall(r'case \.\w+: "([^"\n]+\.mp3)"', (assets / "TrolleySimulation.swift").read_text())
for name in music:
    assert (assets / "Audio" / name).is_file(), f"Missing bundled music: {name}"
    assert f'"/{name}"' in (root / "src/main.cpp").read_text(), f"Missing firmware music: {name}"
subprocess.run(["python3", str(root / "tools/generate_space_audio.py"), "--check"], check=True)
print("Simulator theme catalog and bundled artwork/audio match the firmware resources.")
