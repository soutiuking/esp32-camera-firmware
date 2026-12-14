"""Build and verify a portable firmware snapshot from existing IDF output."""
import hashlib
from io import BytesIO
import json
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

from intelhex import IntelHex
from esptool.bin_image import LoadFirmwareImage
from flasher_core import load_idf_config, validate_plan


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    source = Path(__file__).resolve().parent
    output = source.parent / "ESP32相机_离线烧录包_20261129"
    archive = output.with_suffix(".zip")
    if output.exists() or archive.exists():
        raise FileExistsError(f"Output already exists: {output}")
    executable = source / "ESP32烧录工具.exe"
    profiles = {}
    for model, profile in (("N16R8", "n16r8_psram"), ("N16R2", "n16r2_psram")):
        config = Path("D:/esp32-camera/firmware-unified/build") / profile / "flasher_args.json"
        plan = load_idf_config(config)
        validate_plan(plan)
        profiles[model] = (config, plan)
    output.mkdir()
    shutil.copy2(executable, output / executable.name)
    shutil.copy2(source / "portable-readme.md", output / "使用说明.md")
    manifest = {"snapshot_date": "2026-11-29", "esptool_version": "4.11.0", "profiles": {}}
    for model, (config, plan) in profiles.items():
        directory = output / model
        (directory / "parts").mkdir(parents=True)
        (directory / "hex").mkdir()
        records = []
        files = {}
        pairs = []
        for image in sorted(plan.images, key=lambda i: i.address):
            filename = f"parts/{image.address:06x}_{image.path.name}"
            target = directory / filename
            shutil.copy2(image.path, target)
            files[hex(image.address)] = filename
            pairs.extend((hex(image.address), str(target)))
            records.append({"address": hex(image.address), "file": filename,
                            "source": str(image.path), "sha256": sha256(target)})
        settings = {"flash_mode": plan.mode, "flash_size": plan.size, "flash_freq": plan.frequency}
        portable_config = {"flash_files": files, "flash_settings": settings,
                           "extra_esptool_args": {"chip": plan.chip, "before": "default_reset", "after": "hard_reset", "stub": True}}
        config_target = directory / "flasher_args.json"
        config_target.write_text(json.dumps(portable_config, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        # Prove the portable config resolves only inside the distributed profile.
        portable_plan = load_idf_config(config_target)
        assert all(image.path.is_relative_to(directory.resolve()) for image in portable_plan.images)
        raw = directory / f"camera_{model.lower()}_full_0x0.bin"
        ihex = directory / "hex" / f"camera_{model.lower()}_full.hex"
        for format_name, target in (("raw", raw), ("hex", ihex)):
            command = [sys.executable, "-m", "esptool", "--chip", plan.chip, "merge_bin",
                       "--format", format_name, "--output", str(target), "--flash_mode", plan.mode,
                       "--flash_size", plan.size, "--flash_freq", plan.frequency, *pairs]
            subprocess.run(command, check=True)
        raw_bytes = raw.read_bytes()
        hex_image = IntelHex(str(ihex))
        # Each source segment must appear at its declared offset in both formats.
        for image in portable_plan.images:
            original = image.path.read_bytes()
            segment = raw_bytes[image.address:image.address + len(original)]
            assert hex_image.tobinarray(start=image.address, size=len(original)).tobytes() == segment
            if image.address != 0:
                assert segment == original
            else:
                boot = LoadFirmwareImage(plan.chip, BytesIO(segment))
                assert boot.calculate_checksum() == boot.checksum
                assert not boot.append_digest or boot.stored_digest == boot.calc_digest
        # Verify sparse HEX gaps are all 0xff in the contiguous raw binary.
        assert hex_image.tobinarray(start=0, size=len(raw_bytes)).tobytes() == raw_bytes
        manifest["profiles"][model] = {"chip": plan.chip, "flash_settings": settings,
            "source_config": str(config), "parts": records,
            "merged_bin": raw.relative_to(output).as_posix(), "merged_bin_sha256": sha256(raw),
            "intel_hex": ihex.relative_to(output).as_posix(), "intel_hex_sha256": sha256(ihex)}
    (output / "firmware-manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    sums = [f"{sha256(path)}  {path.relative_to(output).as_posix()}" for path in sorted(output.rglob("*")) if path.is_file()]
    (output / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as bundle:
        for path in sorted(output.rglob("*")):
            if path.is_file():
                bundle.write(path, arcname=f"{output.name}/{path.relative_to(output).as_posix()}")
    with zipfile.ZipFile(archive) as bundle:
        assert bundle.testzip() is None
    print("Verified portable package:", archive)
    print("ZIP SHA256:", sha256(archive))


if __name__ == "__main__":
    main()
