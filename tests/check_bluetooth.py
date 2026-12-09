#!/usr/bin/env python3
"""Drive the real iOS Bluetooth client with a host-only CoreBluetooth double."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="trolley-bluetooth-") as temporary:
    folder = Path(temporary)
    environment = dict(os.environ, CLANG_MODULE_CACHE_PATH=str(folder / "modules"))
    subprocess.run([
        "swiftc", "-emit-library", "-emit-module", "-module-name", "CoreBluetooth",
        str(root / "tests/bluetooth_stub/CoreBluetooth.swift"),
        "-emit-module-path", str(folder / "CoreBluetooth.swiftmodule"),
        "-o", str(folder / "libCoreBluetooth.dylib"),
    ], check=True, env=environment)
    executable = folder / "bluetooth-checks"
    subprocess.run([
        "swiftc", "-I", temporary, "-L", temporary, "-lCoreBluetooth",
        "-Xlinker", "-rpath", "-Xlinker", temporary,
        str(root / "TrolleyApp/TrolleyApp/TrolleyProtocol.swift"),
        str(root / "TrolleyApp/TrolleyApp/TrolleyBluetooth.swift"),
        str(root / "tests/BluetoothChecks.swift"), "-o", str(executable),
    ], check=True, env=environment)
    subprocess.run([str(executable)], check=True)
