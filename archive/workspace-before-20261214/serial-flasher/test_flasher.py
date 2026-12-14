import json
from pathlib import Path
import tempfile
import unittest
from flasher_core import FlashPlan, Image, flash_arguments, load_idf_config, parse_address, validate_plan


class FlashPlanTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)
        self.addCleanup(self.temp.cleanup)

    def image(self, name="固件 with spaces.bin", address=0x10000, length=5000):
        path = self.directory / name
        path.write_bytes(b"\xe9" * length)
        return Image(address, path)

    def test_multi_file_json_preserves_target_and_flash_settings(self):
        app = self.image()
        boot = self.image("boot.bin", 0)
        config = self.directory / "flasher_args.json"
        config.write_text(json.dumps({"flash_files": {"0x10000": app.path.name, "0x0": boot.path.name},
                                      "extra_esptool_args": {"chip": "esp32s3"},
                                      "flash_settings": {"flash_mode": "dio", "flash_size": "16MB", "flash_freq": "40m"}}), encoding="utf-8")
        plan = load_idf_config(config)
        args = flash_arguments(plan, "COM12", "460800")
        self.assertEqual(plan.chip, "esp32s3")
        self.assertIn("16MB", args)
        self.assertLess(args.index(str(boot.path)), args.index(str(app.path)))
        self.assertEqual(args[-1], str(app.path))  # paths remain single argv entries

    def test_overlapping_erase_sectors_rejected(self):
        with self.assertRaisesRegex(ValueError, "重叠"):
            validate_plan(FlashPlan((self.image("a.bin", 0, 5000), self.image("b.bin", 4096))))

    def test_adjacent_sectors_allowed(self):
        self.assertEqual(len(validate_plan(FlashPlan((self.image("a.bin", 0, 4096), self.image("b.bin", 4096))))), 2)

    def test_invalid_addresses(self):
        for address in ("invalid", "-0x1000", "0x1001", "0x8000000"):
            with self.subTest(address=address), self.assertRaises(ValueError):
                parse_address(address)

    def test_missing_empty_and_oversized_images(self):
        for image, size in ((Image(0, self.directory / "missing.bin"), "keep"),
                            (self.image("empty.bin", 0, 0), "keep"),
                            (self.image("large.bin", 0x100000), "1MB")):
            with self.subTest(path=image.path), self.assertRaises(ValueError):
                validate_plan(FlashPlan((image,), size=size))

    def test_no_port_or_empty_plan(self):
        with self.assertRaises(ValueError):
            flash_arguments(FlashPlan((self.image(),)), "", "115200")
        with self.assertRaises(ValueError):
            validate_plan(FlashPlan(()))

    def test_encrypted_config_rejected(self):
        config = self.directory / "flasher_args.json"
        config.write_text(json.dumps({"flash_files": {"0x10000": self.image().path.name}, "app": {"encrypted": "true"}}))
        with self.assertRaisesRegex(ValueError, "加密"):
            load_idf_config(config)


if __name__ == "__main__":
    unittest.main()
