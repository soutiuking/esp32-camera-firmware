import errno
from io import BytesIO
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch
from PIL import Image
import card_core as core


class CardTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='sd-manager-test-')
        self.base = Path(self.temp.name)
        self.card = self.base/'card'
        self.card.mkdir()
        self.source = self.base/'source.png'
        Image.new('RGBA', (900, 500), (60, 140, 190, 120)).save(self.source)

    def tearDown(self):
        self.temp.cleanup()

    def test_convert_baseline_size_and_readback(self):
        written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(errors)
        self.assertEqual(written[0].relative_to(self.card).as_posix(), 'DCIM/SESSION_000001/IMG_000001_000001.JPG')
        with Image.open(written[0]) as image:
            self.assertEqual(image.size, (320, 240))
            self.assertEqual(image.mode, 'RGB')
            self.assertFalse(image.info.get('progressive'))
        photos = core.list_photos(self.card)
        self.assertEqual(len(photos), 1)
        self.assertTrue(photos[0].compatible_name)
        self.assertFalse(list(self.card.rglob('*.TMP')))

    def test_second_import_uses_next_session_without_overwrite(self):
        first, _ = core.import_images(self.card, [self.source], (320, 240))
        data = first[0].read_bytes()
        second, _ = core.import_images(self.card, [self.source], (640, 480))
        self.assertIn('SESSION_000002', str(second[0]))
        self.assertEqual(first[0].read_bytes(), data)
        self.assertEqual(len(core.list_photos(self.card)), 2)

    def test_raw_jpeg_is_identical_and_png_rejected_without_files(self):
        jpeg = self.base/'native.jpg'
        Image.new('RGB', (100, 80), 'orange').save(jpeg, 'JPEG', quality=83)
        written, errors = core.import_images(self.card, [jpeg], None)
        self.assertFalse(errors)
        self.assertEqual(written[0].read_bytes(), jpeg.read_bytes())
        another = self.base/'other';another.mkdir()
        written, errors = core.import_images(another, [self.source], None)
        self.assertFalse(written);self.assertEqual(len(errors), 1)
        self.assertFalse((another/'DCIM').exists())

    def test_invalid_images_leave_no_session(self):
        self.source.write_bytes(b'not a photo')
        written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(written);self.assertTrue(errors)
        self.assertFalse(list(self.card.rglob('SESSION_*')))

    def test_partial_batch_reports_error_and_keeps_successes(self):
        broken = self.base/'broken.jpg';broken.write_bytes(b'bad')
        progress = []
        written, errors = core.import_images(self.card, [self.source, broken, self.source], (320, 240),
            lambda *items: progress.append(items))
        self.assertEqual((len(written), len(errors), len(progress)), (2, 1, 3))
        self.assertTrue(written[1].name.endswith('000003.JPG'))

    def test_full_card_and_sync_failure_cleanup(self):
        class Usage:
            free = 1
        with patch.object(core.shutil, 'disk_usage', return_value=Usage()):
            written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(written);self.assertTrue(errors)
        with patch.object(core.os, 'fsync', side_effect=OSError(errno.EIO, 'injected sync failure')):
            written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(written);self.assertTrue(errors)
        self.assertFalse(list(self.card.rglob('*.TMP')))
        self.assertFalse(list(self.card.rglob('SESSION_*')))

    def test_existing_tmp_and_destination_never_overwritten(self):
        target = self.card/'image.JPG'
        target.with_suffix('.TMP').write_bytes(b'previous interrupted upload')
        with self.assertRaises(FileExistsError):
            core.write_verified(b'new', target)
        self.assertEqual(target.with_suffix('.TMP').read_bytes(), b'previous interrupted upload')
        target.with_suffix('.TMP').unlink()
        target.write_bytes(b'previous image')
        with self.assertRaises(FileExistsError):
            core.write_verified(b'new', target)
        self.assertEqual(target.read_bytes(), b'previous image')
        self.assertFalse(target.with_suffix('.TMP').exists())

    def test_card_disconnected_during_commit_reports_failure(self):
        with patch.object(core, '_publish', side_effect=OSError(errno.ENODEV, 'card disconnected')):
            written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(written);self.assertTrue(errors)
        self.assertFalse(list(self.card.rglob('*.TMP')))

    def test_cancel_keeps_current_complete_file_only(self):
        stop = threading.Event()
        written, errors = core.import_images(self.card, [self.source] * 3, (320, 240),
            lambda *args: stop.set(), stop.is_set)
        self.assertEqual(len(written), 1);self.assertFalse(errors)
        self.assertFalse(list(self.card.rglob('*.TMP')))

    def test_export_readback_and_no_overwrite(self):
        written, _ = core.import_images(self.card, [self.source], (320, 240))
        target = self.base/'export';target.mkdir()
        exported, errors = core.export_photos(self.card, core.list_photos(self.card), target)
        self.assertFalse(errors);self.assertEqual(exported[0].read_bytes(), written[0].read_bytes())
        original = exported[0].read_bytes()
        exported, errors = core.export_photos(self.card, core.list_photos(self.card), target)
        self.assertFalse(exported);self.assertTrue(errors)
        self.assertEqual(next(target.rglob('*.JPG')).read_bytes(), original)
        with self.assertRaises(ValueError):
            core.export_photos(self.card, core.list_photos(self.card), self.card)

    def test_noncamera_directory_readable_but_not_marked_compatible(self):
        folder = self.card/'DCIM'/'other';folder.mkdir(parents=True)
        image = folder/'scene.png';image.write_bytes(self.source.read_bytes())
        self.assertFalse(core.list_photos(self.card)[0].compatible_name)
        self.assertFalse(list(self.card.glob('SESSION_*')))

    def test_session_limit_does_not_overwrite(self):
        (self.card/'DCIM'/'SESSION_999999').mkdir(parents=True)
        written, errors = core.import_images(self.card, [self.source], (320, 240))
        self.assertFalse(written);self.assertTrue(errors)
        self.assertFalse(list(self.card.rglob('*.JPG')))


if __name__ == '__main__':
    unittest.main(verbosity=2)
