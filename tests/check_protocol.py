#!/usr/bin/env python3
"""Exercise both implementations against real packets without connected hardware."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="trolley-protocol-") as temporary:
    folder = Path(temporary)
    cpp = folder / "cpp-checks"
    swift = folder / "swift-checks"
    subprocess.run([
        "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(root / "src"),
        str(root / "tests/protocol_checks.cpp"), "-o", str(cpp),
    ], check=True)
    subprocess.run([str(cpp), temporary], check=True)
    environment = dict(os.environ, CLANG_MODULE_CACHE_PATH=str(folder / "modules"))
    subprocess.run([
        "swiftc", str(root / "TrolleyApp/TrolleyApp/TrolleyProtocol.swift"),
        str(root / "tests/ProtocolChecks.swift"), "-o", str(swift),
    ], check=True, env=environment)
    subprocess.run([str(swift), temporary], check=True)
    subprocess.run([str(cpp), temporary], check=True)
    print("C++ checks passed (all command values, validation, and Swift packet interoperability).")
