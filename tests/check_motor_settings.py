#!/usr/bin/env python3
"""Run the firmware's actual motor-setting handlers with host PWM/NVS doubles."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/main.cpp").read_text()
functions = ["currentMotorSettings", "usbHostActive", "updateMotorPWM", "updateUSBMotorOutput", "changeMotorPWM",
             "motorSpeedToControlSpeed", "controlSpeedToMotorSpeed", "readControlState",
             "applyControlCommand", "restoreSettings", "saveSettingsIfNeeded"]
with tempfile.TemporaryDirectory(prefix="trolley-motor-settings-") as temporary:
    folder = Path(temporary)
    bodies = []
    for name in functions:
        match = re.search(rf"^[^\n]*\b{name}\([^\n]*\) \{{.*?^\}}", source, re.M | re.S)
        assert match, f"Missing firmware function: {name}"
        line = source[:match.start()].count("\n") + 1
        bodies.append(f'#line {line} "src/main.cpp"\n{match.group()}')
    (folder / "MotorSettingsFirmware.inc").write_text("\n\n".join(bodies))
    executable = folder / "motor-settings-checks"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"), "-I", temporary,
        str(root / "tests/motor_settings_checks.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
