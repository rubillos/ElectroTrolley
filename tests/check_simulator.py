#!/usr/bin/env python3
"""Exercise the actual Swift simulator model without launching a UI or playing sound."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import wave

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="trolley-simulator-") as temporary:
    folder = Path(temporary)
    firmware = (root / "src/main.cpp").read_text()
    pixel_type = re.search(r"^struct TrolleyPixel \{.*?^\};", firmware, re.M | re.S)
    assert pixel_type, "Missing firmware pixel type"
    pixel_constants = []
    for name in ("ledBrightness", "gammaLED"):
        constant = re.search(rf"^constexpr [^\n]*\b{name}\s*=\s*[^;]+;", firmware, re.M)
        assert constant, f"Missing firmware pixel constant: {name}"
        pixel_constants.append(constant.group())
    (folder / "PixelTypesFirmware.inc").write_text(pixel_type.group() + "\n" + "\n".join(pixel_constants))
    pixel_functions = []
    for name in ("RGBWPixel", "HSVPixel", "buildGammaTable", "correctedPixel", "musicThemePixel", "clamp8", "sugarPlumPixel", "updateStrip", "setPixel", "wrapToRange", "updateDirectionPixels"):
        function = re.search(rf"^(?:template[^\n]*\n)?[^\n]*\b{name}\([^\n]*\) \{{.*?^\}}", firmware, re.M | re.S)
        assert function, f"Missing firmware pixel function: {name}"
        line = firmware[:function.start()].count("\n") + 1
        pixel_functions.append(f'#line {line} "src/main.cpp"\n{function.group()}')
        if name == "HSVPixel":
            colors = re.findall(r"^TrolleyPixel color\w+\s*=\s*[^\n]+;", firmware, re.M)
            assert colors, "Missing firmware pixel colors"
            pixel_functions.append("\n".join(colors))
    (folder / "PixelOutputFirmware.inc").write_text("\n\n".join(pixel_functions))
    pixel_output = folder / "sugar-plum-output-checks"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"), "-I", temporary,
        str(root / "tests/sugar_plum_output_checks.cpp"), "-o", str(pixel_output),
    ], check=True)
    subprocess.run([str(pixel_output)], check=True)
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
for name in ("warp.wav", "warp-out.wav", "warp-flip.wav", "warp-ambience.mp3"):
    assert (assets / "Audio" / name).is_file(), f"Missing bundled Space audio: {name}"
    assert f'"/{name}"' in (root / "src/main.cpp").read_text(), f"Missing firmware Space audio: {name}"
for name in ("warp.wav", "warp-out.wav", "warp-flip.wav"):
    with wave.open(str(root / "data" / name)) as audio:
        assert (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) == (1, 2, 11025)
        if name != "warp-flip.wav":
            assert audio.getnframes() / audio.getframerate() >= (2.6 if name == "warp.wav" else 3)
        else:
            assert audio.getnframes() > 0
        if name == "warp-out.wav":
            assert audio.getnframes() == 44786, "Update the Space stop tail duration for the new clip"
for name in ("warp-departure.wav", "warp-reverse.wav", "warp-arrival.wav"):
    assert not (root / "data" / name).exists() and not (assets / "Audio" / name).exists()
print("Simulator theme catalog and bundled artwork/audio match the firmware resources.")
