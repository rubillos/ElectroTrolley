#!/usr/bin/env python3
"""Exercise actual FFT, mixer and playback-clock code with a host I2S double."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
dependencies = next((root / ".pio/libdeps" / name for name in ("debug", "release")
                     if (root / ".pio/libdeps" / name / "arduinoFFT/src/arduinoFFT.cpp").is_file()), None)
if dependencies is None:
    raise SystemExit("Install the firmware dependencies first: pio pkg install -e debug")
audio = dependencies / "ESP8266Audio/src"
fft = dependencies / "arduinoFFT/src"
with tempfile.TemporaryDirectory(prefix="trolley-audio-sync-") as temporary:
    executable = Path(temporary) / "audio-sync-checks"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined",
        "-I", str(root / "tests/audio_stub"), "-I", str(root / "src"),
        "-I", str(audio), "-I", str(fft),
        str(root / "tests/audio_sync_checks.cpp"),
        str(root / "src/AudioOutputFFT.cpp"),
        str(root / "src/AudioOutputMixerWithStop.cpp"),
        str(root / "src/AudioOutputI2SClock.cpp"),
        str(audio / "AudioOutputMixer.cpp"), str(fft / "arduinoFFT.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
