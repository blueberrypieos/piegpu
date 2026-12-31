#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The Blueberry Pie OS Authors
# Usage: check-symbols.py --sdk SDK --checker CHECK-SYMBOLS --obj DIR
#   Checks the objects built from Linux sources below DIR. They must define no libSystem
#   symbol and must read no SDK header. CHECK-SYMBOLS is the check-symbols.py that
#   piedisplay-dev installs. It reads the libSystem exports.
import argparse
import importlib.util
from pathlib import Path
import sys

p = argparse.ArgumentParser(description="Reject libSystem definitions and SDK headers in Linux objects")
p.add_argument("--sdk", type=Path, required=True)
p.add_argument("--checker", type=Path, required=True)
p.add_argument("--obj", type=Path, required=True)
a = p.parse_args()
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("check_symbols", a.checker)
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)
exports, origin = checker.libsystem_exports(a.sdk)
linux_objects = list((a.obj / "linux").rglob("*.o"))
linux_objects += list((a.obj / "linuxkpi").glob("lkpi_*.o"))
linux_objects += list((a.obj / "tests").glob("*.o"))
linux_objects += list((a.obj / "daemon").glob("dt.o"))
linux_objects += list((a.obj / "daemon").glob("display_backend.o"))
linux_objects += list((a.obj / "daemon").glob("gpu_backend.o"))
linux_objects += list((a.obj / "daemon").glob("panfrost_backend.o"))
linux_objects += list((a.obj / "daemon").glob("adreno_backend.o"))
if not linux_objects:
    raise SystemExit("No Linux objects below " + str(a.obj))
clashes = checker.defined(linux_objects) & exports
if clashes:
    raise SystemExit("libSystem symbol clashes: " + ", ".join(sorted(clashes)))
for obj in linux_objects:
    dep = obj.with_suffix(".d").read_text()
    if str(a.sdk) in dep or "/usr/include/" in dep or ".framework/" in dep:
        raise SystemExit("SDK header in Linux compile world: " + str(obj))
print(f"symbols: {len(linux_objects)} Linux objects define none of {len(exports)} libSystem exports from {origin}; "
      "Linux headers isolated")
