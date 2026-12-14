"""Direct SD-card image I/O. No device firmware, formatting, or raw-disk access."""
from __future__ import annotations
import ctypes
from ctypes import wintypes
from dataclasses import dataclass
from io import BytesIO
import os
from pathlib import Path
import re
import shutil
from typing import Callable
from PIL import Image, ImageOps

SESSION_RE = re.compile(r'SESSION_([0-9]{6})\Z')
PHOTO_RE = re.compile(r'IMG_([0-9]{6})_([0-9]{6})\.JPG\Z', re.I)
IMAGE_SUFFIXES = {'.jpg', '.jpeg', '.png', '.bmp', '.webp'}
MAX_COUNTER = 999999
MAX_FILE = 32 * 1024 * 1024
Image.MAX_IMAGE_PIXELS = 40_000_000

@dataclass(frozen=True)
class Volume:
    root: Path
    label: str
    filesystem: str
    removable: bool
    free: int
    total: int

@dataclass(frozen=True)
class Photo:
    path: Path
    relative: str
    size: int
    session: int
    number: int
    compatible_name: bool


def volumes() -> list[Volume]:
    """Read drive metadata only. Some USB SD readers report as fixed disks."""
    if os.name != 'nt':
        return []
    api = ctypes.WinDLL('kernel32', use_last_error=True)
    api.GetLogicalDrives.restype = wintypes.DWORD
    api.GetDriveTypeW.argtypes = [wintypes.LPCWSTR]
    api.GetDriveTypeW.restype = wintypes.UINT
    api.GetVolumeInformationW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD), ctypes.POINTER(wintypes.DWORD), ctypes.POINTER(wintypes.DWORD),
        wintypes.LPWSTR, wintypes.DWORD]
    mask = api.GetLogicalDrives()
    found = []
    for number in range(26):
        if not mask & (1 << number):
            continue
        root = Path(chr(65 + number) + ':\\')
        kind = api.GetDriveTypeW(str(root))
        if kind not in (2, 3):
            continue
        label = ctypes.create_unicode_buffer(261)
        fs = ctypes.create_unicode_buffer(261)
        if not api.GetVolumeInformationW(str(root), label, 261, None, None, None, fs, 261):
            continue
        try:
            usage = shutil.disk_usage(root)
        except OSError:
            continue
        found.append(Volume(root, label.value or '未命名', fs.value, kind == 2, usage.free, usage.total))
    return found


def card_root(path: str | Path) -> Path:
    root = Path(path).resolve(strict=True)
    if not root.is_dir():
        raise ValueError('请选择存储卡盘符或测试目录')
    # Resolve once and keep the selected root fixed for the complete operation.
    return root


def _inside(root: Path, path: Path) -> Path:
    resolved = path.resolve()
    if not resolved.is_relative_to(root):
        raise ValueError('路径超出所选存储卡，已停止')
    return resolved


def list_photos(root: Path, cancelled: Callable[[], bool] = lambda: False) -> list[Photo]:
    root = card_root(root)
    dcim = _inside(root, root / 'DCIM')
    if not dcim.exists():
        return []
    result = []
    # Only DCIM is visited; do not walk unrelated files on a selected disk.
    for directory, subdirs, files in os.walk(dcim, followlinks=False):
        if cancelled():
            break
        parent = Path(directory)
        subdirs[:] = [name for name in subdirs if not (parent / name).is_symlink()
                      and _inside(root, parent / name).is_relative_to(root)]
        for name in files:
            path = parent / name
            if path.suffix.lower() not in IMAGE_SUFFIXES or path.is_symlink():
                continue
            resolved = _inside(root, path)
            relative = resolved.relative_to(root).as_posix()
            session = SESSION_RE.fullmatch(parent.name)
            photo = PHOTO_RE.fullmatch(name)
            compatible = bool(parent.parent == dcim and session and photo
                              and int(session[1]) > 0 and int(photo[1]) == int(session[1]) and int(photo[2]) > 0)
            result.append(Photo(resolved, relative, resolved.stat().st_size,
                                int(session[1]) if session else 0, int(photo[2]) if photo else 0, compatible))
    return sorted(result, key=lambda item: (item.session, item.number, item.relative), reverse=True)


def image_bytes(source: Path, box: tuple[int, int] | None) -> bytes:
    """box=None preserves a validated JPEG byte-for-byte; otherwise baseline RGB JPEG."""
    source = Path(source)
    if source.stat().st_size > MAX_FILE:
        raise ValueError('图片超过 32 MB，请先缩小')
    with Image.open(source) as original:
        original.verify()
    if box is None:
        data = source.read_bytes()
        if len(data) < 4 or not data.startswith(b'\xff\xd8') or not data.endswith(b'\xff\xd9'):
            raise ValueError('保留原图模式仅接受完整 JPG/JPEG；PNG 等请选择相机兼容模式')
        return data
    if box not in ((320, 240), (640, 480), (1600, 1200)):
        raise ValueError('不支持的目标尺寸')
    with Image.open(source) as original:
        image = ImageOps.exif_transpose(original)
        image.load()
        # Composite alpha on white, so transparent PNGs do not become black.
        rgba = image.convert('RGBA')
        background = Image.new('RGBA', rgba.size, 'white')
        background.alpha_composite(rgba)
        rgb = background.convert('RGB')
        rgb = ImageOps.contain(rgb, box, Image.Resampling.LANCZOS)
        frame = Image.new('RGB', box, 'black')
        frame.paste(rgb, ((box[0] - rgb.width) // 2, (box[1] - rgb.height) // 2))
        output = BytesIO()
        frame.save(output, 'JPEG', quality=90, progressive=False, optimize=False, subsampling=2)
        return output.getvalue()


def _new_session(root: Path) -> tuple[int, Path]:
    dcim = _inside(root, root / 'DCIM')
    dcim.mkdir(exist_ok=True)
    maximum = 0
    for item in dcim.iterdir():
        match = SESSION_RE.fullmatch(item.name)
        if match:
            maximum = max(maximum, int(match[1]))
    for number in range(maximum + 1, MAX_COUNTER + 1):
        session = _inside(root, dcim / f'SESSION_{number:06d}')
        try:
            session.mkdir()
            return number, session
        except FileExistsError:
            continue
    raise OSError('拍摄批次编号已满，未写入图片')


def _publish(temp: Path, final: Path):
    if os.name == 'nt':
        # Windows rename never replaces an existing destination, including FAT32.
        os.rename(temp, final)
    else:
        # No-replace publication for host tests / POSIX filesystems.
        os.link(temp, final)
        temp.unlink()


def write_verified(data: bytes, final: Path) -> None:
    """Exclusive temp -> fsync -> exact readback -> no-replace publish."""
    temporary = final.with_suffix('.TMP')
    owned = False
    try:
        with temporary.open('xb') as stream:
            owned = True
            offset = 0
            while offset < len(data):
                count = stream.write(data[offset:offset + 65536])
                if not count:
                    raise OSError('写入未完成')
                offset += count
            stream.flush()
            os.fsync(stream.fileno())
        with temporary.open('rb') as check:
            offset = 0
            while True:
                chunk = check.read(65536)
                if not chunk:
                    break
                if chunk != data[offset:offset + len(chunk)]:
                    raise OSError('写入后读取校验不一致')
                offset += len(chunk)
            if offset != len(data):
                raise OSError('写入后长度校验失败')
        _publish(temporary, final)
        owned = False
    finally:
        if owned:
            temporary.unlink(missing_ok=True)


def import_images(root: Path, sources: list[Path], box: tuple[int, int] | None,
                  notify: Callable[[int, int, str], None] = lambda *args: None,
                  cancelled: Callable[[], bool] = lambda: False) -> tuple[list[Path], list[str]]:
    root = card_root(root)
    written, errors = [], []
    batch, session = 0, None
    try:
        for index, source in enumerate(sources, 1):
            if cancelled():
                break
            try:
                data = image_bytes(source, box)
                if cancelled():
                    break
                if shutil.disk_usage(root).free < len(data) + 1024 * 1024:
                    raise OSError('可用空间不足（保留 1 MB 目录空间）')
                if session is None:
                    batch, session = _new_session(root)
                if index > MAX_COUNTER:
                    raise OSError('图片编号已满')
                final = _inside(root, session / f'IMG_{batch:06d}_{index:06d}.JPG')
                write_verified(data, final)
                written.append(final)
                notify(index, len(sources), f'已写入并回读校验：{final.relative_to(root)}')
            except (OSError, ValueError, Image.DecompressionBombError) as error:
                errors.append(f'{source.name}：{error}')
                notify(index, len(sources), errors[-1])
    finally:
        if session is not None:
            try:
                session.rmdir()  # Only an empty directory from this operation.
            except OSError:
                pass
    return written, errors


def export_photos(root: Path, photos: list[Photo], destination: Path,
                  notify: Callable[[int, int, str], None] = lambda *args: None,
                  cancelled: Callable[[], bool] = lambda: False) -> tuple[list[Path], list[str]]:
    root = card_root(root)
    destination = Path(destination).resolve(strict=True)
    if destination.is_relative_to(root):
        raise ValueError('导出目录请选择存储卡以外的电脑文件夹')
    exported, errors = [], []
    for index, photo in enumerate(photos, 1):
        if cancelled():
            break
        try:
            source = _inside(root, photo.path)
            relative = source.relative_to(root)
            if relative.parts[0] != 'DCIM' or source.is_symlink():
                raise ValueError('图片不在所选卡的 DCIM 中')
            target = _inside(destination, destination / relative)
            target.parent.mkdir(parents=True, exist_ok=True)
            if source.stat().st_size > MAX_FILE:
                raise ValueError('文件超过32 MB，未导出')
            data = source.read_bytes()
            write_verified(data, target)
            exported.append(target)
            notify(index, len(photos), f'已导出：{relative}')
        except (OSError, ValueError) as error:
            errors.append(f'{photo.relative}：{error}')
            notify(index, len(photos), errors[-1])
    return exported, errors
