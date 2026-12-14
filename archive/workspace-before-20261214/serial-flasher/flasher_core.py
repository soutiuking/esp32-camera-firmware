"""Validation and esptool arguments shared by the desktop UI and tests."""
from dataclasses import dataclass
import json
from pathlib import Path


@dataclass(frozen=True)
class Image:
    address: int
    path: Path


@dataclass(frozen=True)
class FlashPlan:
    images: tuple[Image, ...]
    chip: str = "auto"
    mode: str = "keep"
    size: str = "keep"
    frequency: str = "keep"


CHIPS = ("auto", "esp32", "esp32s2", "esp32s3", "esp32c2", "esp32c3", "esp32c6", "esp32h2", "esp32p4")
MODES = ("keep", "dio", "qio", "dout", "qout")
SIZES = ("keep", "detect", "1MB", "2MB", "4MB", "8MB", "16MB", "32MB", "64MB", "128MB")
FREQUENCIES = ("keep", "20m", "26m", "40m", "80m", "120m")


def parse_address(value: str) -> int:
    try:
        address = int(value.strip(), 0)
    except ValueError as exc:
        raise ValueError("地址格式不正确，请使用 0x0、0x8000 或 0x10000 这样的格式。") from exc
    if address < 0 or address >= 128 * 1024 * 1024 or address % 4096:
        raise ValueError("烧录地址必须在 0 到 128 MB 之间，并按 0x1000（4 KB）对齐。")
    return address


def validate_plan(plan: FlashPlan) -> tuple[Image, ...]:
    if not plan.images:
        raise ValueError("请先添加要烧录的 bin 文件。")
    for value, allowed, name in ((plan.chip, CHIPS, "芯片"), (plan.mode, MODES, "Flash 模式"),
                                 (plan.size, SIZES, "Flash 容量"), (plan.frequency, FREQUENCIES, "Flash 频率")):
        if value not in allowed:
            raise ValueError(f"不支持的{name}：{value}")
    images = tuple(sorted(plan.images, key=lambda image: image.address))
    previous_end = 0
    for image in images:
        parse_address(hex(image.address))
        if image.path.suffix.lower() != ".bin" or not image.path.is_file():
            raise ValueError(f"找不到有效的 bin 文件：{image.path}")
        length = image.path.stat().st_size
        if length == 0:
            raise ValueError(f"文件为空：{image.path.name}")
        if image.address < previous_end:
            raise ValueError(f"{image.path.name} 的烧录区域与前一个文件重叠（包含 Flash 擦除扇区）。")
        end = image.address + length
        if end > 128 * 1024 * 1024:
            raise ValueError(f"{image.path.name} 超出支持的 Flash 地址范围。")
        if plan.size.endswith("MB") and end > int(plan.size[:-2]) * 1024 * 1024:
            raise ValueError(f"{image.path.name} 超出所选 Flash 容量。")
        previous_end = (end + 4095) // 4096 * 4096
    return images


def load_idf_config(path: Path) -> FlashPlan:
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(data, dict) or not isinstance(data.get("flash_files"), dict):
        raise ValueError("请选择 ESP-IDF 编译目录中的 flasher_args.json。")
    extra = data.get("extra_esptool_args", {})
    if not isinstance(extra, dict):
        raise ValueError("烧录配置中的芯片参数格式不正确。")
    # An ordinary serial flasher must not silently ignore an encryption request.
    if data.get("encrypt") or any("encrypt" in str(arg) for arg in data.get("write_flash_args", [])):
        raise ValueError("此简易工具不支持加密烧录配置。")
    for entry in data.values():
        if isinstance(entry, dict) and str(entry.get("encrypted", "false")).lower() not in ("false", "0", "none"):
            raise ValueError("此简易工具不支持加密烧录配置。")
    settings = data.get("flash_settings", {})
    if not isinstance(settings, dict):
        raise ValueError("Flash 参数格式不正确。")
    images = tuple(Image(parse_address(address), (path.parent / filename).resolve())
                   for address, filename in data["flash_files"].items())
    plan = FlashPlan(images, extra.get("chip", "auto"), settings.get("flash_mode", "keep"),
                     settings.get("flash_size", "keep"), settings.get("flash_freq", "keep"))
    validate_plan(plan)
    return plan


def flash_arguments(plan: FlashPlan, port: str, baud: str) -> list[str]:
    images = validate_plan(plan)
    if not port.strip():
        raise ValueError("请选择串口，插入开发板后可点击“刷新”。")
    if baud not in ("115200", "230400", "460800", "921600"):
        raise ValueError("请选择有效的烧录速度。")
    args = ["--chip", plan.chip, "--port", port.strip(), "--baud", baud,
            "--before", "default_reset", "--after", "hard_reset", "write_flash",
            "--flash_mode", plan.mode, "--flash_size", plan.size, "--flash_freq", plan.frequency]
    for image in images:
        args.extend((hex(image.address), str(image.path)))
    return args
