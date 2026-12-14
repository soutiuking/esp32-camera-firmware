"""Loopback UI lab: shared firmware C, actual JPEGs and an isolated virtual card."""
from __future__ import annotations
import argparse
import ctypes as C
from io import BytesIO
import ipaddress
import json
import math
import os
from pathlib import Path
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.error import HTTPError, URLError
from urllib.parse import urlparse, parse_qs, urlencode
from urllib.request import Request, urlopen

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps
from build_native import build, FIRMWARE

ROOT = Path(__file__).resolve().parent
DATA = Path(os.environ.get("LOCALAPPDATA", str(ROOT.parent / "tmp"))) / "esp32-camera-lab/data"
PAGES = ["取景", "功能菜单", "照片回看", "拍摄设置", "设备信息"]

class UiPhoto(C.Structure):
    _fields_=[("session",C.c_uint32),("number",C.c_uint32),("width",C.c_uint16),("height",C.c_uint16)]

class UiModel(C.Structure):
    _fields_=[("page",C.c_int),("selected",C.c_int),("photo_index",C.c_int),("photo_count",C.c_int),
        ("profile",C.c_int),("sensor",C.c_int),("resolution",C.c_int),("quality",C.c_int),("grid",C.c_int),("review",C.c_int),
        ("card",C.c_int),("camera",C.c_int),("busy",C.c_int),("error",C.c_int),("notice",C.c_int),("battery",C.c_int),
        ("fps10",C.c_int),("max_resolution",C.c_int),("preview_width",C.c_int),("preview_height",C.c_int),
        ("wifi",C.c_int),("wifi_active",C.c_int),("wifi_error",C.c_int),("led1_percent",C.c_int),("led2_percent",C.c_int),("settings_error",C.c_int),
        ("session",C.c_uint32),("number",C.c_uint32),("notice_until",C.c_uint32),("photo",UiPhoto)]

class UiModelOsd(UiModel):
    _fields_=[("show_osd",C.c_int),("loading",C.c_int)]

def normalize_camera_url(value):
    value=value.strip()
    if not value:return None
    if "://" not in value:value="http://"+value
    parsed=urlparse(value)
    if parsed.scheme!="http" or not parsed.hostname or parsed.username or parsed.password or parsed.path not in ("","/") or parsed.query or parsed.fragment:
        raise ValueError("请输入相机的 HTTP 地址，例如 http://192.168.4.1")
    try:
        if parsed.port is not None and not 1<=parsed.port<=65535:raise ValueError
    except ValueError:
        raise ValueError("相机地址端口无效")
    try:address=ipaddress.ip_address(parsed.hostname)
    except ValueError:
        if not parsed.hostname.lower().endswith(".local"):
            raise ValueError("请使用相机热点的局域网 IP 地址")
    else:
        if not (address.is_private or address.is_loopback):
            raise ValueError("请连接相机热点，并使用局域网内的相机地址")
    return f"http://{parsed.netloc}"

def remote_call(base,path,method="GET",body=None,timeout=4):
    headers={"Cache-Control":"no-cache"}
    if body is not None:headers["Content-Type"]="application/json"
    request=Request(base+path,data=body,headers=headers,method=method)
    try:
        with urlopen(request,timeout=timeout) as response:
            return response.status,response.headers,response.read()
    except HTTPError as error:
        return error.code,error.headers,error.read(4096)
    except (URLError,TimeoutError,OSError) as error:
        return 502,None,str(error).encode("utf-8","replace")

def rotate_preview(image,degrees,fixed=False):
    if degrees not in (90,180,270):return image
    from PIL import ImageOps
    rotated=image.rotate(-degrees,expand=True)
    return ImageOps.fit(rotated,image.size,method=Image.Resampling.BILINEAR)

def orient_photo(image,fallback_degrees=0):
    if image.getexif().get(274) is not None:return ImageOps.exif_transpose(image).convert("RGB")
    return image.convert("RGB").rotate(-fallback_degrees,expand=True)

def fit_photo(image):
    # Match the ROM decoder's 1, 1/2, 1/4, 1/8 scaling and centered letterbox.
    scale=0
    while scale<3 and (image.width>>scale>320 or image.height>>scale>240):scale+=1
    w,h=image.width>>scale,image.height>>scale
    if not w or not h or w>320 or h>240:raise OSError("Photo exceeds ROM preview scale")
    frame=Image.new("RGB",(320,240),(0,0,0))
    frame.paste(image.resize((w,h),Image.Resampling.LANCZOS),((320-w)//2,(240-h)//2))
    return frame

def scene(width=960, height=720, variant=0):
    image = Image.new("RGB", (960, 720), "#b6cbd0")
    d = ImageDraw.Draw(image)
    for y in range(720):
        f = y / 720
        d.line((0, y, 960, y), fill=(int(170 + f * 47), int(202 + f * 18), int(210 - f * 15)))
    d.ellipse((710, 80, 810, 180), fill="#eee5bf")
    d.polygon([(0,380),(180,185),(360,400),(500,240),(760,430),(960,310),(960,720),(0,720)],fill="#7f9998")
    d.polygon([(0,460),(260,340),(420,455),(630,270),(960,500),(960,720),(0,720)],fill="#536f6b")
    d.rectangle((0, 470, 960, 720), fill="#94b4b1")
    for i in range(22):
        y = 482 + i * 10
        d.line((80 + i % 3 * 80, y, 880 - i % 5 * 40, y), fill="#aec4ba", width=2)
    d.polygon([(0,720),(0,560),(200,520),(390,720)],fill="#36544c")
    d.polygon([(690,720),(800,550),(960,525),(960,720)],fill="#435f50")
    for x,y,scale in [(80,390,1),(140,450,.7),(870,380,1.2),(930,420,.9)]:
        s=int(100*scale)
        d.rectangle((x-3,y,x+3,y+s),fill="#3d5140")
        d.polygon([(x,y-s),(x-s//2,y+s//3),(x+s//2,y+s//3)],fill="#314d43")
    d.polygon([(440,560),(520,560),(507,576),(452,576)],fill="#9e653b")
    d.line((480,560,480,497),fill="#514d3d",width=3)
    d.polygon([(483,498),(483,549),(525,549)],fill="#e9dac0")
    if variant % 3 == 1: image = image.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    if variant % 3 == 2:
        overlay = Image.new("RGB",image.size,"#d09b65")
        image = Image.blend(image,overlay,.13)
    return image.resize((width,height), Image.Resampling.LANCZOS)

class Lab:
    def __init__(self, data=DATA):
        self.lock = threading.RLock()
        self.data = Path(data)
        self.card_root = self.data / "card/DCIM"
        self.card_root.parent.mkdir(parents=True, exist_ok=True)
        self.lib = C.CDLL(str(build()))
        self.lib.lab_state.restype = C.c_char_p
        self.lib.lab_saved_path.restype = C.c_char_p
        self.lib.lab_photo_path.restype = C.c_char_p
        self.lib.lab_scan.argtypes = [C.c_char_p]
        self.lib.lab_delete_selected.argtypes=[C.c_char_p,C.c_uint]
        self.lib.lab_store_init.argtypes = [C.c_char_p]
        self.lib.lab_store_save.argtypes = [C.c_void_p, C.c_size_t]
        self.lib.lab_render.argtypes = [C.c_uint, C.POINTER(C.c_uint16), C.POINTER(C.c_uint8)]
        self.lib.lab_ui_model_size.restype=C.c_uint
        model_size=self.lib.lab_ui_model_size()
        self.model_type=UiModelOsd if model_size==C.sizeof(UiModelOsd) else UiModel
        if model_size!=C.sizeof(self.model_type):raise RuntimeError("Host UI model layout mismatch")
        self.lib.lab_remote_render_small.argtypes=[C.POINTER(self.model_type),C.c_uint,C.POINTER(C.c_uint16),C.POINTER(C.c_uint8)]
        self.lib.lab_settings_export.argtypes=[C.c_void_p]
        self.lib.lab_settings_import.argtypes=[C.c_void_p,C.c_uint]
        self.lib.lab_photo_valid.argtypes=[C.c_char_p]
        self.lib.lab_photo_page.argtypes=[C.c_char_p,C.c_char_p]
        self.lib.lab_photo_page.restype=C.c_char_p
        self.lib.lab_render_strip.argtypes=[C.c_uint,C.c_int,C.c_int,C.POINTER(C.c_uint16),C.POINTER(C.c_uint8)]
        self.lib.lab_render_small.argtypes=self.lib.lab_render_strip.argtypes
        self.lib.lab_render_startup.argtypes=[C.c_int,C.c_char_p,C.c_int,C.c_int,C.POINTER(C.c_uint16),C.POINTER(C.c_uint8)]
        self.supports_small=bool(self.lib.lab_has_small_display())
        config=(FIRMWARE/'sdkconfig').read_text(encoding='utf-8') if (FIRMWARE/'sdkconfig').exists() else ''
        self.screen_small=self.supports_small and 'CONFIG_CAMERA_LCD_ST7735=y' in config
        self.settings_pending=None
        self.start = time.monotonic()
        self.offset = 0
        self.events = []
        self.revision = 0
        self.pending = None
        self.review_until = 0
        self.last_image = None
        self.gallery_image = None
        self.gallery = []
        self.card = self.camera = True
        self.full = False
        self.write_fail = False
        self.sensor = 5640
        self.scene = scene()
        self.profile = 1
        self.reset(1)

    def now(self): return int((time.monotonic()-self.start)*1000) + self.offset

    def log(self, event, **details):
        self.events.append({"at":self.now(),"event":event,**details})
        self.events = self.events[-100:]
        self.revision += 1

    def reset(self, profile=None):
        if profile is not None: self.profile = profile
        self.pending = None
        self.review_until = 0
        self.gallery_image = None
        self.lib.lab_reset(self.profile, self.now())
        setting_path=self.data/'settings.bin'
        if setting_path.exists():
            contents=setting_path.read_bytes()
            self.lib.lab_settings_import(C.create_string_buffer(contents),len(contents))
        self.lib.lab_wifi_active(self.native_state()['wifi'])
        self.settings_pending=None
        self.lib.lab_hardware(int(self.card),int(self.camera),self.sensor)
        result = self.lib.lab_store_init(str(self.card_root).encode())
        if result: raise RuntimeError(f"Storage init: {result}")
        self.log("启动",profile="N16R2 / PSRAM" if self.profile else "N16R8 / DRAM")

    def state(self):
        self.advance()
        state = json.loads(self.lib.lab_state(self.now()))
        state.update({"pageName":PAGES[state["page"]],"revision":self.revision,
                      "virtualCard":str(self.card_root),"full":self.full,"writeFail":self.write_fail,
                      "events":self.events[-16:],"photos":[str(p.relative_to(self.card_root)) for p in self.gallery],
                      "sharedCore":True,"hardwareEmulation":False,"simulation":True,
                      "firmwareProject":str(FIRMWARE),"supportsSmallDisplay":self.supports_small,
                      "screenSmall":self.screen_small})
        return state

    def native_state(self): return json.loads(self.lib.lab_state(self.now()))

    def advance(self):
        now = self.now()
        self.lib.lab_tick(now)
        if self.settings_pending is not None and now-self.settings_pending>=700:self.commit_settings()
        if self.pending and now >= self.pending["deadline"]:
            pending = self.pending
            self.pending = None
            error = 1 if not self.card else 2 if self.full else 3 if not self.camera else 4 if self.write_fail else 0
            session = number = 0
            if not error:
                w,h = pending["size"]
                photograph = scene(w,h,len(list(self.card_root.glob("SESSION_*/*.JPG"))))
                output = BytesIO()
                photograph.save(output,"JPEG",quality={20:72,15:86,10:94}[pending["quality"]])
                data = output.getvalue()
                buffer = C.create_string_buffer(data)
                result = self.lib.lab_store_save(buffer,len(data))
                if result: error=4
                else:
                    path = Path(self.lib.lab_saved_path().decode())
                    session=self.lib.lab_saved_session();number=self.lib.lab_saved_number()
                    with Image.open(path) as encoded:self.last_image=ImageOps.fit(orient_photo(encoded),(320,240))
                    if pending["review"]: self.review_until=now+1300
                    self.log("照片已保存",path=str(path.relative_to(self.card_root)),bytes=len(data),width=w,height=h)
            if error: self.log("拍照失败",error=error)
            self.lib.lab_capture_done(error,session,number,now)

    def refresh_gallery(self):
        if self.card:
            result=self.lib.lab_scan(str(self.card_root).encode())
            self.gallery=[Path(self.lib.lab_photo_path(i).decode()) for i in range(self.lib.lab_photo_count())] if not result else []
        else:self.gallery=[]
        self.load_gallery(len(self.gallery)-1 if self.gallery else 0)

    def load_gallery(self,index):
        self.gallery_image = None
        if not self.gallery:
            self.lib.lab_gallery(0,0,0,0,0,0);return
        index=max(0,min(index,len(self.gallery)-1))
        path=self.gallery[index]
        match=re.fullmatch(r"IMG_(\d{6})_(\d{6})\.JPG",path.name)
        try:
            with Image.open(path) as image:
                w,h=image.size
                self.gallery_image=ImageOps.fit(orient_photo(image,int(self.native_state().get("rotation",0))),(320,240))
            self.lib.lab_gallery(len(self.gallery),index,int(match[1]),int(match[2]),w,h)
        except (OSError,TypeError):
            self.lib.lab_gallery(len(self.gallery),index,0,0,0,0)
            self.lib.lab_error(5)

    def action(self,action):
        if action==1:
            s=self.native_state()
            self.pending={"deadline":self.now()+650,"size":(s["width"],s["height"]),"quality":s["quality"],"review":s["review"]}
            self.log("K4 拍照",width=s["width"],height=s["height"])
        elif action==2: self.refresh_gallery()
        elif action==3: self.load_gallery(self.native_state()["photoIndex"])
        elif action==4:
            self.lib.lab_wifi_active(self.native_state()['wifi'])
            self.settings_pending=self.now()
            self.log("设置已更新")
        elif action==5:
            selected=self.native_state()
            error=self.lib.lab_delete_selected(str(self.card_root).encode(),self.now())
            if not error:
                self.lib.lab_scan(str(self.card_root).encode())
                self.gallery=[Path(self.lib.lab_photo_path(i).decode()) for i in range(self.lib.lab_photo_count())]
            self.load_gallery(selected['photoIndex'])
            if error:self.lib.lab_error(6)
            self.log("照片删除失败" if error else "照片已删除",error=error)

    def commit_settings(self):
        if self.settings_pending is None:return
        output=C.create_string_buffer(20);self.lib.lab_settings_export(output)
        try:
            temporary=self.data/'settings.tmp';temporary.write_bytes(output.raw)
            temporary.replace(self.data/'settings.bin')
            self.lib.lab_settings_error(0)
            self.log("设置已持久化")
        except OSError as error:
            self.lib.lab_settings_error(1)
            self.log("设置保存失败",error=str(error))
        self.settings_pending=None

    def key(self,key,mode="tap"):
        if key not in (1,2,3,4): raise ValueError("key must be 1..4")
        start=self.now();old_page=self.native_state()['page']
        if mode=="bounce": levels=[(0,1),(4,0),(8,1),(12,0),(17,1),(46,1),(47,1),(60,0),(65,1),(70,0),(100,0)]
        elif mode=="hold": levels=[(0,1),(30,1),(100,1),(500,1),(1000,1),(1010,0),(1040,0)]
        elif mode=="tap": levels=[(0,1),(30,1),(50,0),(80,0)]
        else: raise ValueError("Unknown press mode")
        for elapsed,down in levels:
            action=self.lib.lab_sample(key-1,down,(start+elapsed)&0xffffffff)
            if action:self.action(action)
        self.offset+=levels[-1][0]
        if old_page==3 and self.native_state()['page']!=3:self.commit_settings()
        self.log("按键",key=f"K{key}",mode=mode)

    def photo_page(self,before=''):
        if not self.card or not self.native_state()['wifiActive']:return None
        result=self.lib.lab_photo_page(str(self.card_root).encode(),before.encode())
        if not result:raise ValueError('Invalid cursor or inaccessible card')
        return json.loads(result)

    def photo_file(self,id):
        if not self.lib.lab_photo_valid(id.encode()):raise ValueError('Invalid photo ID')
        path=(self.card_root/id).resolve()
        if not path.is_relative_to(self.card_root.resolve()):raise ValueError('Invalid path')
        return path

    def command(self,data):
        self.advance()
        command=data.get("command")
        if command=="key":self.key(int(data["key"]),data.get("mode","tap"))
        elif command=="reboot":self.reset()
        elif command=="profile":self.reset(1 if data["value"]=="r2" else 0)
        elif command=="sensor":
            sensor=int(data["value"])
            if sensor not in (5640,3660,2640):raise ValueError("Unsupported sensor")
            self.sensor=sensor;self.lib.lab_hardware(int(self.card),int(self.camera),self.sensor)
        elif command=="fault":
            kind=data["kind"]; enabled=bool(data["enabled"])
            if kind=="no_card":self.card=not enabled
            elif kind=="camera":self.camera=not enabled
            elif kind=="full":self.full=enabled
            elif kind=="write":self.write_fail=enabled
            else:raise ValueError("Unknown fault")
            self.lib.lab_hardware(int(self.card),int(self.camera),self.sensor)
            if self.native_state()["page"]==2:self.refresh_gallery()
            self.log("故障注入",kind=kind,enabled=enabled)
        else:raise ValueError("Unknown command")
        return self.state()

    def frame(self,small=False):
        self.advance()
        s=self.native_state()
        if s["page"]==2 and self.gallery_image is not None:base=self.gallery_image.copy()
        elif self.now()<self.review_until and self.last_image is not None:base=self.last_image.copy()
        else:
            base=self.scene.resize((320,240) if s["profile"] else (160,120),Image.Resampling.LANCZOS)
            if not s["profile"]:base=base.resize((320,240),Image.Resampling.NEAREST)
        if small and not self.supports_small:raise ValueError('Selected firmware has no native ST7735 UI')
        w,h=(160,128) if small else (320,240)
        pixels=np.zeros(w*h,dtype=np.uint16);mask=np.zeros(w*h,dtype=np.uint8)
        if small:self.lib.lab_render_small(self.now(),0,h,pixels.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
        else:self.lib.lab_render(self.now(),pixels.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
        rgb=np.stack((((pixels>>11)&31)*255//31,((pixels>>5)&63)*255//63,(pixels&31)*255//31),axis=-1).astype(np.uint8).reshape(h,w,3)
        if s["page"]==0:base=rotate_preview(base,int(s.get("rotation",0)),bool(s.get("rotationFixed")))
        backdrop=np.array(base)
        # The actual panel receives RGB565, including the decoded photo pixels.
        backdrop[:,:,0]=((backdrop[:,:,0].astype(np.uint16)>>3)*255//31).astype(np.uint8)
        backdrop[:,:,1]=((backdrop[:,:,1].astype(np.uint16)>>2)*255//63).astype(np.uint8)
        backdrop[:,:,2]=((backdrop[:,:,2].astype(np.uint16)>>3)*255//31).astype(np.uint8)
        if small:
            physical=np.zeros((128,160,3),dtype=np.uint8);physical[4:124]=backdrop[::2,::2];backdrop=physical
        backdrop[mask.reshape(h,w).astype(bool)]=rgb[mask.reshape(h,w).astype(bool)]
        output=BytesIO();Image.fromarray(backdrop).save(output,"PNG")
        return output.getvalue()

    def composite_remote_camera(self,jpeg,state):
        model=self.model_type()
        if isinstance(model,UiModelOsd):
            model.show_osd=int(state.get("showOsd",1));model.loading=int(state.get("loading",0))
        model.page=int(state.get("page",0));model.selected=int(state.get("selected",0))
        model.photo_index=int(state.get("photoIndex",0));model.photo_count=int(state.get("photoCount",0))
        model.profile=int(state.get("profile",2));model.sensor=int(state.get("sensor",0))
        dimensions={(320,240):0,(640,480):1,(800,600):2,(1600,1200):3,(1920,1080):4}
        model.resolution=dimensions.get((int(state.get("width",320)),int(state.get("height",240))),0)
        quality=int(state.get("quality",15));model.quality=0 if quality>=20 else 2 if quality<=10 else 1
        model.grid=int(state.get("grid",0));model.review=int(state.get("review",1))
        model.card=int(state.get("card",0));model.camera=int(state.get("camera",0));model.busy=int(state.get("busy",0))
        model.error=int(state.get("error",0));model.notice=int(state.get("notice",0));model.battery=-1
        model.fps10=int(float(state.get("fps",0))*10);model.max_resolution=int(state.get("maxResolution",4))
        model.preview_width=int(state.get("previewWidth",320));model.preview_height=int(state.get("previewHeight",240))
        model.wifi=int(state.get("wifi",1));model.wifi_active=int(state.get("wifiActive",0));model.wifi_error=int(state.get("wifiError",0))
        model.led1_percent=int(state.get("led1Percent",20));model.led2_percent=int(state.get("led2Percent",20))
        model.settings_error=int(state.get("settingsError",0));model.session=int(state.get("session",0));model.number=int(state.get("number",0))
        model.notice_until=0;model.photo.session=int(state.get("photoSession",0));model.photo.number=int(state.get("photoNumber",0))
        with Image.open(BytesIO(jpeg)) as encoded:
            camera=(ImageOps.fit(orient_photo(encoded,int(state.get("rotation",0))),(160,120),method=Image.Resampling.NEAREST) if state.get("page")==2 else encoded.convert("RGB").resize((160,120),Image.Resampling.NEAREST))
            if state.get("page",0)==0:camera=rotate_preview(camera,int(state.get("rotation",0)),bool(state.get("rotationFixed")))
        backdrop=np.zeros((128,160,3),dtype=np.uint8);backdrop[4:124]=np.asarray(camera)
        now=self.now();pixels=np.zeros(160*128,dtype=np.uint16);mask=np.zeros(160*128,dtype=np.uint8)
        self.lib.lab_remote_render_small(C.byref(model),now,pixels.ctypes.data_as(C.POINTER(C.c_uint16)),mask.ctypes.data_as(C.POINTER(C.c_uint8)))
        rgb=np.stack(((((pixels>>11)&31)*255//31),(((pixels>>5)&63)*255//63),((pixels&31)*255//31)),axis=-1).astype(np.uint8).reshape(128,160,3)
        backdrop[mask.reshape(128,160).astype(bool)]=rgb[mask.reshape(128,160).astype(bool)]
        output=BytesIO();Image.fromarray(backdrop).save(output,"PNG")
        return output.getvalue()

class Handler(BaseHTTPRequestHandler):
    server_version="CameraLab/1.0"
    def log_message(self,*args):pass
    def send(self,status,content,kind,headers=None):
        self.send_response(status);self.send_header("Content-Type",kind)
        self.send_header("Content-Length",str(len(content)));self.send_header("Cache-Control","no-store")
        for name,value in (headers or {}).items():self.send_header(name,value)
        self.send_header("X-Content-Type-Options","nosniff")
        self.send_header("Content-Security-Policy","default-src 'self'; img-src 'self' blob:; style-src 'self'; script-src 'self'; connect-src 'self'; frame-ancestors 'self'")
        self.end_headers();self.wfile.write(content)
    def remote_base(self):
        with self.server.remote_lock:return self.server.remote_base
    def remote_response(self,path,method="GET",body=None,timeout=4):
        base=self.remote_base()
        if not base:return 409,None,b"Connect to the camera first"
        return remote_call(base,path,method,body,timeout)
    def remote_state(self):
        status,headers,content=self.remote_response("/api/state")
        if status!=200:return self.send(status,content,"text/plain; charset=utf-8")
        try:
            state=json.loads(content)
            state.update({"remote":True,"remoteBase":self.remote_base(),
                          "pageName":PAGES[state["page"]] if 0<=state.get("page",-1)<len(PAGES) else "相机"})
            return self.send(200,json.dumps(state,ensure_ascii=False).encode(),"application/json; charset=utf-8")
        except (ValueError,KeyError,TypeError):
            return self.send(502,b"Invalid camera state response","text/plain")
    def remote_stream(self):
        base=self.remote_base()
        if not base:return self.send(409,b"Connect to the camera first","text/plain")
        parsed=urlparse(base);port=(parsed.port or 80)+1
        host=f"[{parsed.hostname}]" if ":" in parsed.hostname else parsed.hostname
        stream_url=f"http://{host}:{port}/api/stream.mjpg"
        try:
            with urlopen(Request(stream_url,headers={"Cache-Control":"no-cache"}),timeout=10) as upstream:
                if upstream.status!=200:return self.send(upstream.status,upstream.read(4096),"text/plain")
                self.send_response(200)
                self.send_header("Content-Type",upstream.headers.get("Content-Type","multipart/x-mixed-replace;boundary=frame"))
                self.send_header("Cache-Control","no-store, no-cache")
                self.send_header("Connection","close")
                self.end_headers();self.close_connection=True
                while True:
                    chunk=upstream.read1(8192)
                    if not chunk:break
                    self.wfile.write(chunk);self.wfile.flush()
        except (HTTPError,URLError,TimeoutError,OSError,BrokenPipeError,ConnectionError):
            pass
    def do_GET(self):
        parsed=urlparse(self.path);path=parsed.path;query=parse_qs(parsed.query)
        if path=="/api/remote/state":return self.remote_state()
        if path=="/api/remote/stream.mjpg":return self.remote_stream()
        if path=="/api/remote/preview.jpg":
            status,headers,content=self.remote_response("/api/preview.jpg",timeout=5)
            return self.send(status,content,headers.get("Content-Type","image/jpeg") if headers else "text/plain")
        if path=="/api/remote/photos":
            before=query.get("before",[""])[0]
            if before and not re.fullmatch(r"SESSION_\d{6}/IMG_\d{6}_\d{6}\.JPG",before):
                return self.send(400,b"Invalid photo cursor","text/plain")
            upstream_path="/api/photos"+("?"+urlencode({"before":before},safe="/") if before else "")
            status,headers,content=self.remote_response(upstream_path)
            return self.send(status,content,headers.get("Content-Type","application/json") if headers else "text/plain")
        if path=="/api/remote/photo":
            photo_id=query.get("id",[""])[0]
            if not re.fullmatch(r"SESSION_\d{6}/IMG_\d{6}_\d{6}\.JPG",photo_id):
                return self.send(400,b"Invalid photo ID","text/plain")
            download=query.get("download",[""])[0]=="1"
            upstream_path="/api/photo?"+urlencode({"id":photo_id,"download":"1" if download else "0"},safe="/")
            status,headers,content=self.remote_response(upstream_path,timeout=10)
            extra={"Content-Disposition":f'attachment; filename="{photo_id.rsplit("/",1)[-1]}"'} if download and status==200 else None
            return self.send(status,content,headers.get("Content-Type","image/jpeg") if headers else "text/plain",extra)
        if path=="/api/remote/screen.png":
            status,headers,content=self.remote_response("/api/screen.raw")
            if status!=200:return self.send(status,content,"text/plain")
            try:
                width=int(headers.get("X-Screen-Width","0"));height=int(headers.get("X-Screen-Height","0"))
                if not (1<=width<=320 and 1<=height<=240) or len(content)!=width*height*2:raise ValueError("Invalid LCD frame")
                pixels=np.frombuffer(content,dtype=">u2").astype(np.uint16)
                red=(((pixels>>11)&31)*255//31).astype(np.uint8)
                green=(((pixels>>5)&63)*255//63).astype(np.uint8)
                blue=((pixels&31)*255//31).astype(np.uint8)
                if headers.get("X-Screen-BGR")=="1":red,blue=blue,red
                rgb=np.stack((red,green,blue),axis=-1).reshape(height,width,3)
                if headers.get("X-Screen-Invert")=="1":rgb=255-rgb
                if headers.get("X-Screen-Mirror-X")=="1":rgb=np.flip(rgb,axis=1)
                if headers.get("X-Screen-Mirror-Y")=="1":rgb=np.flip(rgb,axis=0)
                output=BytesIO();Image.fromarray(rgb).save(output,"PNG")
                return self.send(200,output.getvalue(),"image/png")
            except (ValueError,TypeError,KeyError) as error:
                return self.send(502,str(error).encode(),"text/plain")
        if path=="/api/remote/composite.png":
            status,headers,raw_state=self.remote_response("/api/state")
            if status!=200:return self.send(status,raw_state,"text/plain")
            try:device_state=json.loads(raw_state)
            except (ValueError,TypeError):return self.send(502,b"Invalid camera state","text/plain")
            if not device_state.get("camera"):
                return self.send(503,b"Camera is not detected; check camera power, flex orientation, SCCB and boot log","text/plain")
            if device_state.get("page")==2 and device_state.get("photoCount",0):
                session=int(device_state.get("photoSession",0));number=int(device_state.get("photoNumber",0))
                if not session or not number:return self.send(503,b"Update firmware for selected-photo support","text/plain")
                photo_id=f"SESSION_{session:06d}/IMG_{session:06d}_{number:06d}.JPG"
                status,headers,jpeg=self.remote_response("/api/photo?"+urlencode({"id":photo_id},safe="/"),timeout=10)
            elif device_state.get("page")==0:
                status,headers,jpeg=self.remote_response("/api/preview.jpg",timeout=5)
                if status==200:self.server.remote_last_jpeg=jpeg
            else:
                status=200;jpeg=getattr(self.server,"remote_last_jpeg",b"")
                if not jpeg:
                    blank=BytesIO();Image.new("RGB",(160,120)).save(blank,"JPEG");jpeg=blank.getvalue()
            if status!=200:return self.send(status,jpeg,"text/plain")
            try:return self.send(200,self.server.lab.composite_remote_camera(jpeg,device_state),"image/png")
            except (OSError,ValueError,TypeError) as error:return self.send(502,str(error).encode(),"text/plain")
        with self.server.lab.lock:
            if path=="/api/state":return self.send(200,json.dumps(self.server.lab.state(),ensure_ascii=False).encode(),"application/json; charset=utf-8")
            if path=="/frame.png":
                small=query.get('screen',[''])[0]=='st7735'
                if small and not self.server.lab.supports_small:return self.send(400,b'No ST7735 renderer in selected firmware','text/plain')
                return self.send(200,self.server.lab.frame(small=small),"image/png")
            if path in ('/api/photos','/api/photo','/api/preview.jpg'):
                lab=self.server.lab
                lab.advance();s=lab.native_state()
                if not s['wifiActive']:return self.send(503,b'Enable Wi-Fi in camera settings','text/plain')
                if path=='/api/preview.jpg':
                    if not lab.camera or s['busy'] or s['page']!=0:return self.send(503,b'Live view paused','text/plain')
                    image=lab.scene.resize((s['previewWidth'],s['previewHeight']))
                    output=BytesIO();image.save(output,'JPEG',quality=86)
                    return self.send(200,output.getvalue(),'image/jpeg')
                if not lab.card:return self.send(503,b'No card','text/plain')
                if s['busy']:return self.send(503,b'Storage busy','text/plain')
                try:
                    if path=='/api/photos':
                        page=lab.photo_page(query.get('before',[''])[0])
                        return self.send(200,json.dumps(page).encode(),'application/json')
                    file=lab.photo_file(query.get('id',[''])[0])
                    if not file.is_file():return self.send(404,b'Photo not found','text/plain')
                    content=file.read_bytes()
                    headers={'Content-Disposition':f'attachment; filename="{file.name}"'} if query.get('download',[''])[0]=='1' else None
                    return self.send(200,content,'image/jpeg',headers)
                except ValueError as error:return self.send(400,str(error).encode(),'text/plain')
        files={"/lab":"index.html","/lab-app.js":"app.js","/lab-style.css":"style.css"}
        if path in files:
            file=ROOT/"web"/files[path]
            return self.send(200,file.read_bytes(),{".html":"text/html; charset=utf-8",".js":"text/javascript; charset=utf-8",".css":"text/css; charset=utf-8"}[file.suffix])
        if path in ('/','/app.js','/style.css'):
            file=FIRMWARE/'main/web'/({'/':'index.html','/app.js':'app.js','/style.css':'style.css'}[path])
            return self.send(200,file.read_bytes(),{'.html':'text/html; charset=utf-8','.js':'text/javascript; charset=utf-8','.css':'text/css; charset=utf-8'}[file.suffix])
        return self.send(404,b"Not found","text/plain")
    def do_POST(self):
        # No cross-origin writes; only loopback clients and same-origin UI.
        origin=self.headers.get("Origin")
        if origin and origin not in (f"http://127.0.0.1:{self.server.server_port}",f"http://localhost:{self.server.server_port}"):
            length=int(self.headers.get('Content-Length','0'))
            if 0<length<=4096:self.rfile.read(length)
            return self.send(403,b"Origin rejected","text/plain")
        parsed=urlparse(self.path)
        try:
            size=int(self.headers.get("Content-Length","0"))
            if not 0<size<=4096:raise ValueError("Invalid request size")
            body=self.rfile.read(size)
            data=json.loads(body)
            if not isinstance(data,dict):raise ValueError("Expected a JSON object")
            if parsed.path=="/api/remote/connect":
                target=normalize_camera_url(str(data.get("url","")))
                if not target:raise ValueError("Enter the camera address")
                status,headers,content=remote_call(target,"/api/state")
                if status!=200:return self.send(502,content,"text/plain")
                with self.server.remote_lock:self.server.remote_base=target
                return self.remote_state()
            if parsed.path=="/api/remote/disconnect":
                with self.server.remote_lock:self.server.remote_base=None
                return self.send(200,b'{"disconnected":true}',"application/json")
            if parsed.path=="/api/remote/key":
                key=data.get("key")
                if type(key) is not int or key not in (1,2,3,4):raise ValueError("key must be 1..4")
                status,headers,content=self.remote_response("/api/key","POST",json.dumps({"key":key}).encode())
                kind=headers.get("Content-Type","application/json") if headers else "text/plain"
                return self.send(status,content,kind)
            if parsed.path=="/api/key":
                key=data.get("key")
                if type(key) is not int or key not in (1,2,3,4):raise ValueError("key must be 1..4")
                with self.server.lab.lock:
                    if not self.server.lab.native_state()['wifiActive']:return self.send(503,b"Wi-Fi disabled","text/plain")
                    self.server.lab.command({"command":"key","key":key,"mode":"tap"})
                return self.send(202,b'{"queued":true}',"application/json")
            if parsed.path!="/api/command":return self.send(404,b"Not found","text/plain")
            with self.server.lab.lock:result=self.server.lab.command(data)
            return self.send(200,json.dumps(result,ensure_ascii=False).encode(),"application/json; charset=utf-8")
        except (ValueError,KeyError,TypeError) as error:
            return self.send(400,json.dumps({"error":str(error)}).encode(),"application/json")

def main():
    parser=argparse.ArgumentParser();parser.add_argument("--port",type=int,default=8765)
    parser.add_argument("--data",type=Path,default=DATA);args=parser.parse_args()
    lab=Lab(args.data)
    server=ThreadingHTTPServer(("127.0.0.1",args.port),Handler);server.lab=lab
    server.remote_base=None;server.remote_lock=threading.Lock()
    server.remote_last_jpeg=b""
    print(f"Camera UI Lab: http://127.0.0.1:{args.port}",flush=True)
    print(f"Virtual card: {lab.card_root}",flush=True)
    try:server.serve_forever()
    except KeyboardInterrupt:pass
    finally:server.server_close()

if __name__=="__main__":main()
