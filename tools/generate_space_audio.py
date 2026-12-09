#!/usr/bin/env python3
"""Synthesize original warp effects; no external recordings or packages needed."""
import argparse
from io import BytesIO
import math
from pathlib import Path
import random
import struct
import wave

ROOT = Path(__file__).resolve().parents[1]
RATE = 11025  # Match the bells: the firmware mixer does not resample inputs.
DURATIONS = {"warp-departure.wav": 1.2, "warp-reverse.wav": 0.4, "warp-arrival.wav": 0.6}


def synthesize(name):
    duration = DURATIONS[name]
    random_source = random.Random(5260)
    phase = 0.0
    fast_noise = slow_noise = 0.0
    samples = []
    for index in range(round(duration * RATE)):
        time = index / RATE
        noise = random_source.uniform(-1, 1)
        fast_noise += 0.55 * (noise - fast_noise)
        slow_noise += 0.045 * (noise - slow_noise)
        texture = fast_noise - slow_noise
        if name == "warp-departure.wav" and time < 0.8:
            progress = time / 0.8
            frequency = 180 + 1350 * progress * progress
            phase += math.tau * frequency / RATE
            turbine = math.sin(phase) + 0.28 * math.sin(phase * 2) + 0.12 * math.sin(phase * 3)
            value = (0.08 + 0.3 * progress) * turbine + texture * progress * 0.15
            # Fade into the whoosh without a click at the 0.8-second jump cue.
            value *= min(1, (0.8 - time) / 0.012)
        elif name == "warp-arrival.wav":
            progress = time / duration
            frequency = 130 + 950 * (1 - progress) ** 2
            phase += math.tau * frequency / RATE
            value = (0.4 * math.sin(phase) + texture * 0.65) * math.exp(-progress * 3)
        else:
            jump_time = time - 0.8 if name == "warp-departure.wav" else time
            progress = jump_time / 0.4
            frequency = 170 + 1150 * math.exp(-progress * 5)
            phase += math.tau * frequency / RATE
            attack = min(1, jump_time / 0.012)
            value = (texture * 1.8 + 0.35 * math.sin(phase)) * math.exp(-progress * 3.5) * attack
        envelope = min(1, time / 0.012, (duration - time) / 0.04)
        samples.append(value * envelope)
    # Leave headroom for a simultaneous bell; keep the final sample at zero.
    gain = 0.65 / max(abs(value) for value in samples)
    pcm = [round(value * gain * 32767) for value in samples]
    pcm[-1] = 0
    output = BytesIO()
    with wave.open(output, "wb") as audio:
        audio.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        audio.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))
    return output.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify committed assets without writing them")
    arguments = parser.parse_args()
    for name in DURATIONS:
        payload = synthesize(name)
        for directory in [ROOT / "data", ROOT / "TrolleySim/TrolleySim/Audio"]:
            path = directory / name
            if arguments.check:
                assert path.read_bytes() == payload, f"Regenerate {path}"
            else:
                path.write_bytes(payload)
        print(f"{'Verified' if arguments.check else 'Generated'} {name}: {DURATIONS[name]:.1f}s, mono 16-bit {RATE} Hz")


if __name__ == "__main__":
    main()
