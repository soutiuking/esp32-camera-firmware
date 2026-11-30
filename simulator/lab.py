"""Reusable local command interface: start, state, key, screenshot and tests."""
from pathlib import Path
import argparse
import json
import os
import subprocess
import sys
import time
from urllib.request import Request,urlopen

ROOT=Path(__file__).resolve().parent
URL="http://127.0.0.1:8765"

def state():
    with urlopen(URL+"/api/state",timeout=3) as response:return json.load(response)

def main():
    parser=argparse.ArgumentParser()
    sub=parser.add_subparsers(dest="action",required=True)
    sub.add_parser("start");sub.add_parser("state");sub.add_parser("test")
    key=sub.add_parser("key");key.add_argument("key",type=int,choices=range(1,5));key.add_argument("--mode",choices=["tap","bounce","hold"],default="tap")
    command=sub.add_parser("command");command.add_argument("json")
    screenshot=sub.add_parser("screenshot");screenshot.add_argument("path",type=Path)
    args=parser.parse_args()
    if args.action=="test":
        raise SystemExit(subprocess.call([sys.executable,str(ROOT/"test_lab.py")],cwd=ROOT))
    if args.action=="start":
        try:
            current=state()
            from build_native import FIRMWARE
            if current.get('firmwareProject')!=str(FIRMWARE):
                raise SystemExit('A simulator with a different firmware source is running; stop that server before switching CAMERA_FIRMWARE_ROOT.')
            print(URL);return
        except OSError:pass
        # Compile in the foreground so errors are visible before starting.
        from build_native import build
        build()
        logs=Path(os.environ.get("LOCALAPPDATA",str(ROOT.parent/"tmp")))/"esp32-camera-lab"
        logs.mkdir(parents=True,exist_ok=True)
        with (logs/"server.log").open("ab") as output:
            subprocess.Popen([sys.executable,str(ROOT/"server.py")],cwd=ROOT,stdout=output,stderr=output,
                             creationflags=subprocess.CREATE_NO_WINDOW if os.name=="nt" else 0,
                             start_new_session=os.name!="nt")
        deadline=time.monotonic()+12
        while time.monotonic()<deadline:
            try:state();print(URL);return
            except OSError:time.sleep(.2)
        raise SystemExit(f"Service did not start; see {logs/'server.log'}")
    if args.action=="screenshot":
        args.path.parent.mkdir(parents=True,exist_ok=True)
        args.path.write_bytes(urlopen(URL+"/frame.png",timeout=5).read());print(args.path.resolve());return
    if args.action in ("key","command"):
        data={"command":"key","key":args.key,"mode":args.mode} if args.action=="key" else json.loads(args.json)
        request=Request(URL+"/api/command",data=json.dumps(data).encode(),headers={"Content-Type":"application/json"})
        with urlopen(request,timeout=5) as response:result=json.load(response)
    else:result=state()
    print(json.dumps(result,ensure_ascii=False,indent=2))

if __name__=="__main__":main()
