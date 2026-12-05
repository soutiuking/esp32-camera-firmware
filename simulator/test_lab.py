"""Behavior checks against the same compiled C modules used by the board."""
import json
import ctypes as C
import numpy as np
import struct
from io import BytesIO
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from PIL import Image
from server import Lab, Handler, rotate_preview
import threading
from http.server import ThreadingHTTPServer
from urllib.request import Request, urlopen
from urllib.parse import quote
from urllib.error import HTTPError

class LabTests(unittest.TestCase):
    def setUp(self):
        self.directory=tempfile.TemporaryDirectory(prefix="s3test-")
        self.lab=Lab(Path(self.directory.name))
    def tearDown(self):self.directory.cleanup()
    def key(self,key,mode="tap"):
        return self.lab.command({"command":"key","key":key,"mode":mode})
    def finish(self):
        self.lab.offset+=800;self.lab.advance();return self.lab.state()
    def fault(self,kind,enabled):return self.lab.command({"command":"fault","kind":kind,"enabled":enabled})
    def setting(self,index):
        if self.lab.native_state()['page']!=0:self.key(1)
        self.key(3)
        for _ in range(index):self.key(3)
        self.key(4);self.key(1)

    def test_persistent_defaults_leds_wifi_resolution(self):
        s=self.lab.state();self.assertEqual((s['led1Percent'],s['led2Percent'],s['wifi'],s['wifiActive']),(20,20,1,1))
        self.setting(0);self.setting(1);self.setting(5);self.setting(6)
        s=self.lab.state();self.assertEqual((s['width'],s['quality'],s['wifiActive'],s['led1Percent'],s['led2Percent']),(640,20,1,30,30))
        self.lab.reset();s=self.lab.state()
        self.assertEqual((s['width'],s['quality'],s['wifiActive'],s['led1Percent'],s['led2Percent']),(640,20,1,30,30))
        self.assertEqual((s['previewWidth'],s['previewHeight'],s['previewQuality']),(320,240,9 if s.get('rotationFixed') else 15))
        self.setting(4);self.assertEqual((self.lab.state()['wifi'],self.lab.state()['wifiActive']),(0,0))
        self.lab.reset();self.assertEqual((self.lab.state()['wifi'],self.lab.state()['wifiActive']),(0,0))
        # Preserve the saved quality across settings versions.
        previous=bytearray((self.lab.data/'settings.bin').read_bytes())
        previous[2]=2;previous[4]=1
        checksum=2166136261
        for value in previous[:16]:checksum=((checksum^value)*16777619)&0xffffffff
        previous[16:20]=checksum.to_bytes(4,'little')
        (self.lab.data/'settings.bin').write_bytes(previous)
        self.lab.reset();self.assertEqual(self.lab.state()['quality'],15)
        # Preserve an explicit Wi-Fi-off preference from the known-good firmware.
        legacy=bytearray((self.lab.data/'settings.bin').read_bytes())
        legacy[2]=1;legacy[7]=0
        checksum=2166136261
        for value in legacy[:16]:checksum=((checksum^value)*16777619)&0xffffffff
        legacy[16:20]=checksum.to_bytes(4,'little')
        (self.lab.data/'settings.bin').write_bytes(legacy)
        self.lab.reset();self.assertEqual((self.lab.state()['wifi'],self.lab.state()['wifiActive']),(0,0))
        self.lab.reset()
        self.assertEqual((self.lab.state()['wifi'],self.lab.state()['wifiActive']),(0,0))
        self.key(4);self.finish()
        file=next(self.lab.card_root.glob('SESSION_*/*.JPG'))
        with Image.open(file) as image:self.assertEqual(image.size,(640,480))
        # The exact shared binary format rejects corruption and future versions.
        bytes_=bytearray((self.lab.data/'settings.bin').read_bytes());bytes_[8]^=1
        (self.lab.data/'settings.bin').write_bytes(bytes_)
        self.lab.reset();s=self.lab.state()
        self.assertEqual((s['width'],s['quality'],s['led1Percent'],s['led2Percent'],s['wifi'],s['wifiActive']),(320,10,20,20,1,1))

    def test_fixed_preview_direction_and_settings(self):
        if not self.lab.native_state().get('rotationFixed'):self.skipTest('Selected firmware has no fixed orientation')
        self.assertEqual(self.lab.state()['rotation'],270)
        self.key(3)
        for _ in range(self.lab.state().get('settingsCount',7)):self.key(3)
        self.assertEqual(self.lab.state()['selected'],0)
        self.key(1);self.lab.reset()
        self.assertEqual(self.lab.state()['rotation'],270)
        image=Image.new('RGB',(320,240))
        for color,box in [('red',(0,0,160,120)),('green',(160,0,320,120)),
                          ('blue',(0,120,160,240)),('white',(160,120,320,240))]:image.paste(color,box)
        rotated=rotate_preview(image,270,True)
        self.assertEqual(rotated.size,(320,240))
        self.assertEqual(rotated.getpixel((1,1)),(0,128,0))

    def test_osd_toggle_masks_and_persistence(self):
        if 'showOsd' not in self.lab.native_state():self.skipTest('Selected firmware has no OSD toggle')
        self.assertEqual(self.lab.state()['showOsd'],1)
        def check_masks(visible):
            for small in (False,True):
                if small and not self.lab.supports_small:continue
                w,h=(160,128) if small else (320,240)
                pixels=np.zeros(w*h,dtype=np.uint16);mask=np.zeros(w*h,dtype=np.uint8)
                if small:
                    self.lab.lib.lab_render_small(self.lab.now(),0,h,pixels.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
                    region=mask.reshape(h,w)[92:112]
                else:
                    self.lab.lib.lab_render(self.lab.now(),pixels.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
                    region=mask.reshape(h,w)[193:212,8:312]
                self.assertEqual(bool(region.any()),visible)
                self.assertTrue(mask.reshape(h,w)[:20].any())
                self.assertTrue(mask.reshape(h,w)[-16:].any())
        check_masks(True)
        original=self.lab.state()
        self.setting(7)
        self.assertEqual(self.lab.state()['showOsd'],0)
        self.assertEqual(self.lab.state()['width'],original['width'])
        self.assertEqual(self.lab.state()['quality'],original['quality'])
        check_masks(False)
        self.lab.reset();self.assertEqual(self.lab.state()['showOsd'],0);check_masks(False)
        self.setting(7);self.lab.reset()
        self.assertEqual(self.lab.state()['showOsd'],1);check_masks(True)
        # An old settings record defaults to the previous visible OSD behavior.
        settings=bytearray((self.lab.data/'settings.bin').read_bytes())
        settings[2]=5;settings[11]=0
        checksum=2166136261
        for value in settings[:16]:checksum=((checksum^value)*16777619)&0xffffffff
        settings[16:20]=checksum.to_bytes(4,'little')
        (self.lab.data/'settings.bin').write_bytes(settings)
        self.lab.reset();self.assertEqual(self.lab.state()['showOsd'],1)

    def test_gallery_confirm_cancel_and_delete(self):
        if not self.lab.lib.lab_has_gallery_delete():self.skipTest('Selected firmware has no gallery delete')
        self.key(4);self.finish()
        self.key(4);self.finish()
        files={p.name:p.read_bytes() for p in self.lab.card_root.glob('SESSION_*/*.JPG')}
        self.key(2)
        self.assertEqual(self.lab.state()['photoCount'],2)
        self.key(4)
        self.assertEqual((self.lab.state()['page'],self.lab.state()['selected']),(2,1))
        self.assertEqual(len(list(self.lab.card_root.glob('SESSION_*/*.JPG'))),2)
        self.key(1)
        self.assertEqual((self.lab.state()['page'],self.lab.state()['selected']),(2,0))
        for p in self.lab.card_root.glob('SESSION_*/*.JPG'):self.assertEqual(p.read_bytes(),files[p.name])
        self.key(4);self.key(4)
        self.assertEqual((self.lab.state()['photoCount'],self.lab.state()['photoIndex']),(1,0))
        self.assertEqual(self.lab.state()['notice'],3)
        remaining=next(self.lab.card_root.glob('SESSION_*/*.JPG'))
        self.assertEqual(remaining.read_bytes(),files[remaining.name])
        self.key(4);self.key(4)
        self.assertEqual((self.lab.state()['photoCount'],self.lab.state()['busy']),(0,0))
        self.assertFalse(list(self.lab.card_root.glob('SESSION_*/*.JPG')))
        self.key(1);self.key(4);self.finish()
        self.assertEqual(len(list(self.lab.card_root.glob('SESSION_*/*.JPG'))),1)

    def test_saved_photo_keeps_capture_angle(self):
        if not self.lab.native_state().get('rotationFixed'):self.skipTest('Selected firmware has no fixed capture rotation')
        self.key(4);self.finish()
        file=next(self.lab.card_root.glob('SESSION_*/*.JPG'))
        original=file.read_bytes()
        with Image.open(file) as encoded:
            self.assertEqual(encoded.getexif().get(274),8)
            from PIL import ImageOps
            expected=ImageOps.fit(ImageOps.exif_transpose(encoded).convert('RGB'),(320,240))
        self.setting(1) # Changing photo quality cannot change the stored direction.
        self.key(2)
        self.assertEqual(self.lab.state()['rotation'],270)
        np.testing.assert_array_equal(np.asarray(self.lab.gallery_image),np.asarray(expected))
        self.assertEqual(file.read_bytes(),original)
        self.lab.reset();self.key(2)
        np.testing.assert_array_equal(np.asarray(self.lab.gallery_image),np.asarray(expected))

    def test_pixel_parity_full_frame_and_firmware_strips(self):
        for target in ['live','settings','wifi','menu']:
            if target=='settings':self.key(3)
            if target=='wifi':
                for _ in range(5):self.key(3)
            if target=='menu':self.key(1);self.key(1)
            now=self.lab.now()
            full=np.zeros(76800,dtype=np.uint16);mask=np.zeros(76800,dtype=np.uint8)
            self.lab.lib.lab_render(now,full.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
            for y in range(0,240,4):
                stripe=np.zeros(1280,dtype=np.uint16);smask=np.zeros(1280,dtype=np.uint8)
                self.lab.lib.lab_render_strip(now,y,4,stripe.ctypes.data_as(C.POINTER(C.c_uint16)),smask.ctypes.data_as(C.POINTER(C.c_uint8)))
                np.testing.assert_array_equal(smask,mask[y*320:(y+4)*320])
                active=smask.astype(bool)
                np.testing.assert_array_equal(stripe[active],full[y*320:(y+4)*320][active])

    def test_settings_write_failure_preserves_previous_values(self):
        self.setting(5)
        previous=(self.lab.data/'settings.bin').read_bytes()
        with patch.object(Path,'replace',side_effect=OSError('injected write failure')):
            self.setting(5)
        self.assertEqual(self.lab.state()['settingsError'],1)
        self.assertEqual((self.lab.data/'settings.bin').read_bytes(),previous)
        self.setting(5)
        self.assertEqual(self.lab.state()['settingsError'],0)
        self.lab.reset()
        self.assertEqual(self.lab.state()['led1Percent'],50)

    def test_native_small_ui_pixels_and_physical_preview(self):
        if not self.lab.supports_small:self.skipTest('Selected firmware has no small-screen renderer')
        # Exercise every settings row, all menus, gallery, a fault and a busy overlay.
        states=[]
        def check():
            now=self.lab.now()
            full=np.zeros(160*128,dtype=np.uint16);mask=np.zeros(160*128,dtype=np.uint8)
            self.lab.lib.lab_render_small(now,0,128,full.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
            for y in range(0,128,4):
                stripe=np.zeros(640,dtype=np.uint16);smask=np.zeros(640,dtype=np.uint8)
                self.lab.lib.lab_render_small(now,y,4,stripe.ctypes.data_as(C.POINTER(C.c_uint16)),smask.ctypes.data_as(C.POINTER(C.c_uint8)))
                np.testing.assert_array_equal(smask,mask[y*160:(y+4)*160])
                active=smask.astype(bool)
                np.testing.assert_array_equal(stripe[active],full[y*160:(y+4)*160][active])
            with Image.open(BytesIO(self.lab.frame(small=True))) as image:self.assertEqual(image.size,(160,128))
            states.append((full.copy(),mask.copy()))
            return full,mask
        native,mask=check()
        # The same white OV5640 glyph has the same full-resolution raster in both layouts.
        large=np.zeros(76800,dtype=np.uint16);large_mask=np.zeros(76800,dtype=np.uint8)
        self.lab.lib.lab_render(self.lab.now(),large.ctypes.data_as(C.POINTER(C.c_uint16)),large_mask.ctypes.data_as(C.POINTER(C.c_uint8)))
        np.testing.assert_array_equal(native.reshape(128,160)[2:18,34:82]==0xffff,
                                      large.reshape(240,320)[6:22,54:102]==0xef7c)
        self.key(3)
        setting_count=self.lab.state().get('settingsCount',7)
        for row in range(setting_count):
            check()
            if row<setting_count-1:self.key(3)
        self.key(1);self.key(1)
        for row in range(4):
            check()
            if row<3:self.key(3)
        self.key(4);check() # info
        self.key(1);self.key(4);check();self.finish();self.lab.offset+=1500
        self.key(2);check();self.key(1);self.fault('camera',True);check()
        self.assertGreater(len(states),14)

    def test_startup_screen_hidden_background_and_strip_parity(self):
        if not self.lab.supports_small:self.skipTest('Selected firmware has no startup renderer')
        for small,w,h in [(1,160,128),(0,320,240)]:
            full=np.zeros(w*h,dtype=np.uint16);mask=np.zeros(w*h,dtype=np.uint8)
            self.lab.lib.lab_render_startup(small,b'CAMERA...',0,h,full.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
            self.assertTrue(np.all(mask==1))
            self.assertGreater(np.count_nonzero(full==0),w*h*.9)
            self.assertTrue(set(np.unique(full)).issubset({0,0xffff,0xffe0}))
            for y in range(0,h,4):
                stripe=np.zeros(w*4,dtype=np.uint16);smask=np.zeros(w*4,dtype=np.uint8)
                self.lab.lib.lab_render_startup(small,b'CAMERA...',y,4,stripe.ctypes.data_as(C.POINTER(C.c_uint16)),smask.ctypes.data_as(C.POINTER(C.c_uint8)))
                np.testing.assert_array_equal(stripe,full[y*w:(y+4)*w])
                self.assertTrue(np.all(smask==1))

    def test_web_gallery_pagination_and_photo_ids(self):
        folder=self.lab.card_root/'SESSION_000001';folder.mkdir(parents=True)
        for number in range(1,62):(folder/f'IMG_000001_{number:06}.JPG').write_bytes(b'\xff\xd8test\xff\xd9')
        seen=[];cursor=''
        for _ in range(4):
            page=self.lab.photo_page(cursor);seen.extend(p['number'] for p in page['photos'])
            for p in page['photos']:self.assertEqual(p['bytes'],8)
            if not page['more']:break
            cursor=page['next']
        self.assertEqual(seen,list(range(61,0,-1)))
        for bad in ['../settings.bin','SESSION_000001/../settings.bin','SESSION_000001/IMG_000002_000001.JPG','SESSION_000000/IMG_000000_000001.JPG','SESSION_000001/IMG_000001_000001.TMP','SESSION_000001\\IMG_000001_000001.JPG']:
            self.assertFalse(self.lab.lib.lab_photo_valid(bad.encode()))

    def test_http_download_original_and_companion_controls(self):
        service=ThreadingHTTPServer(('127.0.0.1',0),Handler);service.lab=self.lab
        thread=threading.Thread(target=service.serve_forever,daemon=True);thread.start()
        base=f'http://127.0.0.1:{service.server_port}'
        try:
            with urlopen(base+'/',timeout=2) as response:
                html=response.read().decode();self.assertIn('data-key=',html);self.assertIn('照片相册',html)
            for key,expected_page in [(1,1),(1,0),(3,3),(1,0)]:
                request=Request(base+'/api/key',data=json.dumps({'key':key}).encode(),headers={'Content-Type':'application/json'})
                with urlopen(request,timeout=2) as response:self.assertEqual(response.status,202)
                self.assertEqual(self.lab.native_state()['page'],expected_page)
            with urlopen(base+'/api/photos',timeout=2) as response:
                self.assertEqual(json.load(response)['photos'],[])
            self.key(4);self.finish()
            with urlopen(base+'/api/photos',timeout=2) as response:page=json.load(response)
            id=page['photos'][0]['id'];original=self.lab.photo_file(id).read_bytes()
            with urlopen(base+'/api/photo?id='+id+'&download=1',timeout=2) as response:
                self.assertIn('attachment;',response.headers['Content-Disposition']);self.assertEqual(response.read(),original)
            with urlopen(base+'/api/preview.jpg',timeout=2) as response:
                with Image.open(BytesIO(response.read())) as image:self.assertEqual(image.size,(320,240))
            with self.assertRaises(HTTPError) as caught:urlopen(base+'/api/photo?id=../settings.bin',timeout=2)
            self.assertEqual(caught.exception.code,400)
            self.setting(4)
            with self.assertRaises(HTTPError) as caught:urlopen(base+'/api/photos',timeout=2)
            self.assertEqual(caught.exception.code,503)
        finally:service.shutdown();service.server_close();thread.join()

    def test_key_mapping_and_navigation(self):
        self.assertEqual(self.key(1)["page"],1)
        self.assertEqual(self.key(3)["selected"],1)
        self.assertEqual(self.key(4)["page"],2)
        self.assertEqual(self.key(1)["page"],0)
        self.assertEqual(self.key(3)["page"],3)
        self.assertEqual(self.key(4)["width"],640)
        self.key(3);self.key(4)
        self.assertEqual(self.lab.state()["quality"],20)
        self.key(1)
        self.assertEqual(self.key(4)["busy"],1)
        self.assertEqual(self.finish()["number"],1)

    def test_capture_jpeg_reboot_and_gallery(self):
        self.assertFalse(self.lab.card_root.exists())
        self.key(4);s=self.finish()
        self.assertEqual((s["session"],s["number"]),(1,1))
        self.key(4);self.finish()
        self.lab.reset();self.key(4);self.finish()
        files=sorted(self.lab.card_root.glob("SESSION_*/*.JPG"))
        self.assertEqual(len(files),3)
        self.assertEqual(files[-1].name,"IMG_000002_000001.JPG")
        for path in files:
            with Image.open(path) as image:self.assertEqual(image.size,(320,240));image.verify()
        s=self.key(2)
        self.assertEqual((s["page"],s["photoCount"],s["photoIndex"]),(2,3,2))
        self.assertIsNotNone(self.lab.gallery_image)
        self.assertEqual(self.key(2)["photoIndex"],1)
        self.assertEqual(self.key(3)["photoIndex"],2)
        self.key(1);self.assertEqual(self.lab.state()["page"],0)

    def test_software_debounce_and_long_hold(self):
        self.key(4,"bounce");s=self.finish()
        self.assertEqual(s["presses"][3],1)
        self.assertEqual(len(list(self.lab.card_root.glob("SESSION_*/*.JPG"))),1)
        self.key(4,"hold");s=self.finish()
        self.assertEqual(s["presses"][3],2)
        self.assertEqual(len(list(self.lab.card_root.glob("SESSION_*/*.JPG"))),2)
        # A short pulse below 30 ms must not create a new event.
        now=self.lab.now()
        self.lab.lib.lab_sample(3,1,now);self.lab.lib.lab_sample(3,0,now+20)
        self.lab.lib.lab_sample(3,0,now+60)
        self.assertEqual(self.lab.state()["presses"][3],2)

    def test_failures_do_not_create_photos(self):
        self.fault("no_card",True);self.assertEqual(self.key(4)["error"],1)
        self.assertIsNone(self.lab.pending)
        self.fault("no_card",False)
        for kind,code in [("full",2),("write",4)]:
            self.fault(kind,True);self.key(4);self.assertEqual(self.finish()["error"],code)
            self.assertFalse(self.lab.card_root.exists());self.fault(kind,False)
        self.fault("camera",True);self.assertEqual(self.key(4)["error"],3)
        self.fault("camera",False);self.key(4);self.assertEqual(self.finish()["error"],0)

    def test_r8_profile_limits_and_persistence(self):
        self.key(4);self.finish()
        self.lab.reset(0)
        self.key(3);self.key(4)
        s=self.lab.state();self.assertEqual((s["width"],s["height"]),(160,120))
        self.key(1);self.key(4);self.finish()
        files=sorted(self.lab.card_root.glob("SESSION_*/*.JPG"))
        self.assertEqual(len(files),2)
        with Image.open(files[-1]) as image:self.assertEqual(image.size,(160,120))

    def test_bounded_gallery_and_invalid_names(self):
        folder=self.lab.card_root/"SESSION_000001";folder.mkdir(parents=True)
        for number in range(1,111):(folder/f"IMG_000001_{number:06}.JPG").write_bytes(b"\xff\xd8\xff\xd9")
        (folder/"IMG_000001_999999.TMP").write_bytes(b"ignored")
        (folder/"IMG_000002_999999.JPG").write_bytes(b"mismatched session")
        self.lab.lib.lab_scan(str(self.lab.card_root).encode())
        self.assertEqual(self.lab.lib.lab_photo_count(),96)
        self.assertTrue(self.lab.lib.lab_photo_path(0).decode().endswith("000015.JPG"))
        self.assertTrue(self.lab.lib.lab_photo_path(95).decode().endswith("000110.JPG"))

    def test_render_all_pages(self):
        for action in [None,1,3,3,4,1,2,1,3]:
            if action:self.key(action)
            png=self.lab.frame()
            with Image.open(BytesIO(png)) as image:
                self.assertEqual(image.size,(320,240));self.assertGreaterEqual(len(image.getcolors(100000)),4)

    def test_loopback_http_contract(self):
        service=ThreadingHTTPServer(('127.0.0.1',0),Handler);service.lab=self.lab
        thread=threading.Thread(target=service.serve_forever,daemon=True);thread.start()
        base=f'http://127.0.0.1:{service.server_port}'
        try:
            with urlopen(base+'/api/state',timeout=2) as response:
                self.assertTrue(json.load(response)['sharedCore'])
            if self.lab.supports_small:
                with urlopen(base+'/frame.png?screen=st7735',timeout=2) as response:
                    with Image.open(BytesIO(response.read())) as image:self.assertEqual(image.size,(160,128))
            with urlopen(base+'/frame.png',timeout=2) as response:
                self.assertEqual(response.headers['Content-Type'],'image/png')
                self.assertTrue(response.read().startswith(b'\x89PNG'))
            request=Request(base+'/api/command',data=b'[]',headers={'Content-Type':'application/json'})
            with self.assertRaises(HTTPError) as caught:urlopen(request,timeout=2)
            self.assertEqual(caught.exception.code,400)
            request=Request(base+'/api/command',data=b'{"command":"reboot"}',headers={'Origin':'https://example.com','Content-Type':'application/json'})
            with self.assertRaises(HTTPError) as caught:urlopen(request,timeout=2)
            self.assertEqual(caught.exception.code,403)
        finally:service.shutdown();service.server_close();thread.join()

    def test_wifi_host_connect_screen_photos_and_remote_keys(self):
        pressed=[]
        device_page=[0];device_photo=[1];requested_photos=[]
        photo_id='SESSION_000001/IMG_000001_000001.JPG'
        preview_output=BytesIO();Image.new('RGB',(320,240),(24,96,180)).save(preview_output,'JPEG',quality=85);preview_jpeg=preview_output.getvalue()
        from http.server import BaseHTTPRequestHandler
        class Camera(BaseHTTPRequestHandler):
            def log_message(self,*args):pass
            def do_GET(self):
                if self.path=='/api/state':
                    content=json.dumps({"page":device_page[0],"photoCount":2,"photoSession":1,"photoNumber":device_photo[0],"sensor":3660,"card":1,"camera":1,"busy":0,"error":0,
                        "width":1920,"height":1080,"quality":10,"session":1,"number":7,"led1":1,"led2":0,
                        "fps":12.5,"wifiActive":1}).encode()
                    self.send_response(200);self.send_header("Content-Length",str(len(content)));self.end_headers();self.wfile.write(content)
                elif self.path=='/api/screen.raw':
                    content=struct.pack(">4H",0xf800,0x07e0,0x001f,0xffff)
                    self.send_response(200);self.send_header("Content-Length",str(len(content)))
                    self.send_header("X-Screen-Width","2");self.send_header("X-Screen-Height","2")
                    self.send_header("X-Screen-Invert","1");self.send_header("X-Screen-Mirror-X","1");self.end_headers();self.wfile.write(content)
                elif self.path.startswith('/api/preview.jpg'):
                    content=preview_jpeg;self.send_response(200);self.send_header("Content-Type","image/jpeg");self.send_header("Content-Length",str(len(content)));self.end_headers();self.wfile.write(content)
                elif self.path=='/api/photos':
                    content=json.dumps({"photos":[{"id":photo_id,"session":1,"number":1,"bytes":1234}],"more":False,"next":""}).encode()
                    self.send_response(200);self.send_header("Content-Type","application/json");self.send_header("Content-Length",str(len(content)));self.end_headers();self.wfile.write(content)
                elif self.path.startswith('/api/photo?'):
                    requested_photos.append(self.path)
                    if device_page[0]==2 and "%2F" in self.path.upper():return self.send_error(400,"Invalid photo ID")
                    content=preview_jpeg if device_page[0]==2 else b"fake-jpeg";self.send_response(200);self.send_header("Content-Type","image/jpeg");self.send_header("Content-Length",str(len(content)));self.end_headers();self.wfile.write(content)
                else:self.send_error(404)
            def do_POST(self):
                if self.path!='/api/key':return self.send_error(404)
                length=int(self.headers.get("Content-Length","0"));pressed.append(json.loads(self.rfile.read(length))["key"])
                content=b'{"queued":true}';self.send_response(202);self.send_header("Content-Length",str(len(content)));self.end_headers();self.wfile.write(content)
        camera=ThreadingHTTPServer(('127.0.0.1',0),Camera)
        camera_thread=threading.Thread(target=camera.serve_forever,daemon=True);camera_thread.start()
        service=ThreadingHTTPServer(('127.0.0.1',0),Handler);service.lab=self.lab
        service.remote_base=None;service.remote_lock=threading.Lock()
        service_thread=threading.Thread(target=service.serve_forever,daemon=True);service_thread.start()
        base=f'http://127.0.0.1:{service.server_port}'
        camera_url=f'http://127.0.0.1:{camera.server_port}'
        try:
            request=Request(base+'/api/remote/connect',data=json.dumps({"url":camera_url}).encode(),headers={"Content-Type":"application/json"})
            with urlopen(request,timeout=3) as response:
                state=json.load(response);self.assertTrue(state["remote"]);self.assertEqual(state["sensor"],3660)
            with urlopen(base+'/api/remote/screen.png',timeout=3) as response:
                with Image.open(BytesIO(response.read())) as image:
                    self.assertEqual(image.size,(2,2));self.assertEqual(image.getpixel((0,0)),(255,0,255))
                    self.assertEqual(image.getpixel((1,0)),(0,255,255))
            with urlopen(base+'/api/remote/preview.jpg',timeout=3) as response:
                self.assertEqual(response.headers.get_content_type(),'image/jpeg')
                self.assertEqual(response.read(),preview_jpeg)
            if self.lab.supports_small:
                with urlopen(base+'/api/remote/composite.png',timeout=3) as response:
                    with Image.open(BytesIO(response.read())) as image:
                        self.assertEqual(image.size,(160,128))
                        self.assertNotEqual(image.getpixel((80,60)),(0,0,0))
            if self.lab.supports_small:
                device_page[0]=2
                for number in (1,2):
                    device_photo[0]=number
                    with urlopen(base+'/api/remote/composite.png',timeout=3) as response:
                        with Image.open(BytesIO(response.read())) as image:self.assertEqual(image.size,(160,128))
                    self.assertEqual(requested_photos[-1],f'/api/photo?id=SESSION_000001/IMG_000001_{number:06d}.JPG')
                device_page[0]=0
            with urlopen(base+'/api/remote/photos',timeout=3) as response:self.assertEqual(json.load(response)["photos"][0]["id"],photo_id)
            photo_url=base+'/api/remote/photo?id='+quote(photo_id,safe='')
            with urlopen(photo_url,timeout=3) as response:self.assertEqual(response.read(),b"fake-jpeg")
            request=Request(base+'/api/remote/key',data=b'{"key":4}',headers={"Content-Type":"application/json"})
            with urlopen(request,timeout=3) as response:self.assertEqual(response.status,202)
            self.assertEqual(pressed,[4])
        finally:
            service.shutdown();service.server_close();service_thread.join()
            camera.shutdown();camera.server_close();camera_thread.join()

if __name__=="__main__":unittest.main(verbosity=2)
