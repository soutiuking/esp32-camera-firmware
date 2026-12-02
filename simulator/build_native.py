"""Build the exact firmware UI/storage C modules as a host shared library."""
from pathlib import Path
import argparse
import hashlib
import os
import shutil
import subprocess

PROJECT = Path(__file__).resolve().parents[1]
FIRMWARE = Path(os.environ.get("CAMERA_FIRMWARE_ROOT", str(PROJECT / "firmware" / "new" / "R2"))).resolve()
if not (FIRMWARE / "main/ui_model.c").is_file():
    raise RuntimeError(f"Invalid CAMERA_FIRMWARE_ROOT: {FIRMWARE}")
SOURCE_ID = hashlib.sha256(str(FIRMWARE).encode("utf-8")).hexdigest()[:12]
BUILD = Path(os.environ.get("LOCALAPPDATA", str(PROJECT / "tmp"))) / "esp32-camera-lab" / ("native-" + SOURCE_ID)

def build():
    sources = ["ui_model.c", "ui_render.c", "ui_pixels.c", "photo_store.c", "photo_gallery.c", "photo_access.c"]
    small_ui=(FIRMWARE/'main/ui_render_small.c').exists()
    if small_ui:sources.append('ui_render_small.c')
    inputs = [FIRMWARE / "main" / name for name in sources]
    inputs += list((FIRMWARE / "main").glob("*.h"))
    inputs += [PROJECT / "simulator/native_bridge.c", Path(__file__).resolve()]
    inputs += list((FIRMWARE / "tests/lcc_compat").glob("*.h"))
    output = BUILD / ("camera_lab.dll" if os.name == "nt" else "camera_lab.so")
    if output.exists() and output.stat().st_mtime > max(p.stat().st_mtime for p in inputs):
        return output
    BUILD.mkdir(parents=True, exist_ok=True)
    shutil.copytree(FIRMWARE / "main", BUILD / "main", dirs_exist_ok=True)
    shutil.copytree(FIRMWARE / "tests/lcc_compat", BUILD / "compat", dirs_exist_ok=True)
    shutil.copy2(PROJECT / "simulator/native_bridge.c", BUILD / "native_bridge.c")
    if os.name == "nt":
        lcc = Path(os.environ.get("CAMERA_LCC_ROOT", "E:/matlab-tools/sys/lcc64/lcc64"))
        compiler = lcc / "bin/lcc64.exe"
        if not compiler.exists():
            raise RuntimeError("Set CAMERA_LCC_ROOT to the installed LCC64 compiler directory")
        objects = []
        for source in [*(BUILD / "main" / name for name in sources), BUILD / "native_bridge.c"]:
            obj = BUILD / (source.stem + ".obj")
            command = [str(compiler), "-I" + str(lcc / "include64"),
                       "-I" + str(BUILD / "main"), "-I" + str(BUILD / "compat"),
                       "-Fo" + str(obj), str(source)]
            if small_ui:command.insert(1,'-DUI_HAS_SMALL_DISPLAY=1')
            # The test compatibility headers supply POSIX file calls on Windows.
            if source.name in ("photo_store.c", "photo_gallery.c", "photo_access.c"):
                prefix = BUILD / (source.stem + "_host.c")
                prefix.write_text('#include <stdio.h>\n#include <string.h>\n#include <unistd.h>\n#include "main/' + source.name + '"\n')
                command[-1] = str(prefix)
            subprocess.run(command, check=True, cwd=BUILD)
            objects.append(str(obj))
        subprocess.run([str(lcc / "bin/lcclnk64.exe"), "-dll", "-L" + str(lcc / "lib64"),
                        "-o", str(output), *objects], check=True, cwd=BUILD)
    else:
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O2", "-shared", "-fPIC", *(['-DUI_HAS_SMALL_DISPLAY=1'] if small_ui else []),
                        "-I", str(BUILD / "main"), *map(str, [*(BUILD / "main" / name for name in sources), BUILD / "native_bridge.c"]),
                        "-o", str(output)], check=True, cwd=BUILD)
    return output

if __name__ == "__main__":
    print(build())
