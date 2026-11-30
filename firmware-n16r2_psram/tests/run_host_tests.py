"""Run storage tests against the real C implementation on a temporary filesystem.

Linux/macOS: python tests/run_host_tests.py (needs cc).
Windows LCC: python tests/run_host_tests.py --lcc-root <compiler directory>
Only the Windows test shim stubs successful fsync; SD durability is a hardware test.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--lcc-root", type=Path)
args = parser.parse_args()
tests = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix="camera-store-tests-") as directory:
    work = Path(directory)
    # Keep native compiler inputs ASCII even when the original project is not.
    shutil.copytree(tests.parent / "main", work / "main")
    shutil.copytree(tests, work / "tests", ignore=shutil.ignore_patterns("__pycache__"))
    runner = work / ("test_photo_store.exe" if os.name == "nt" else "test_photo_store")
    if args.lcc_root:
        root = args.lcc_root.resolve()
        subprocess.run([
            str(root / "bin/lcc64.exe"),
            "-I" + str(root / "include64"), "-I" + str(work / "tests/lcc_compat"),
            "-Fo" + str(work / "test_photo_store.obj"), str(work / "tests/test_photo_store.c"),
        ], check=True, cwd=work)
        subprocess.run([
            str(root / "bin/lcclnk64.exe"), "-subsystem", "console",
            "-L" + str(root / "lib64"), "-o", str(runner), str(work / "test_photo_store.obj"),
        ], check=True, cwd=work)
    else:
        subprocess.run([
            os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-g", str(work / "tests/test_photo_store.c"), "-o", str(runner),
        ], check=True, cwd=work)
    fixtures = work / "card"
    fixtures.mkdir()
    subprocess.run([str(runner), str(fixtures).replace("\\", "/")], check=True, cwd=work)
