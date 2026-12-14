"""Minimal stdio MCP adapter for the loopback camera UI lab (no dependencies)."""
import base64
import json
from pathlib import Path
import subprocess
import sys
import time
from urllib.request import Request, urlopen

ROOT=Path(__file__).resolve().parents[1]
URL="http://127.0.0.1:8765"
TOOLS=[
 {"name":"camera_state","description":"Read the local camera UI, LEDs, virtual-card photos and recent events. Starts the local simulator if needed.","inputSchema":{"type":"object","properties":{},"additionalProperties":False}},
 {"name":"camera_key","description":"Press a simulated K1-K4 button through the firmware's actual software-debounce code. K4 shoots/confirms.","inputSchema":{"type":"object","properties":{"key":{"type":"integer","minimum":1,"maximum":4},"mode":{"type":"string","enum":["tap","bounce","hold"]}},"required":["key"],"additionalProperties":False}},
 {"name":"camera_environment","description":"Change local simulated hardware, inject a fault, or reboot the UI. No real hardware is accessed.","inputSchema":{"type":"object","properties":{"command":{"type":"string","enum":["reboot","profile","sensor","fault"]},"value":{"type":["string","integer"]},"kind":{"type":"string","enum":["no_card","full","camera","write"]},"enabled":{"type":"boolean"}},"required":["command"],"additionalProperties":False}},
 {"name":"camera_screenshot","description":"Return the actual 320x240 PNG drawn by the same C UI renderer as the ESP32 firmware.","inputSchema":{"type":"object","properties":{},"additionalProperties":False}}
]

def call_api(path,data=None):
    request=Request(URL+path,data=json.dumps(data).encode() if data is not None else None,
                    headers={"Content-Type":"application/json"} if data is not None else {})
    with urlopen(request,timeout=8) as response:return response.read()

def ensure_server():
    try:call_api("/api/state");return
    except OSError:pass
    subprocess.run([sys.executable,str(ROOT/"simulator/lab.py"),"start"],check=True,
                   stdout=sys.stderr,stderr=sys.stderr,cwd=ROOT)

def handle(message):
    method=message.get("method");params=message.get("params",{})
    if method=="initialize":return {"protocolVersion":"2024-11-05","capabilities":{"tools":{}},"serverInfo":{"name":"esp32-camera-lab","version":"0.3.0"}}
    if method=="ping":return {}
    if method=="tools/list":return {"tools":TOOLS}
    if method=="tools/call":
        name=params.get("name");args=params.get("arguments",{})
        if name not in {tool["name"] for tool in TOOLS}:raise ValueError("Unknown tool")
        ensure_server()
        if name=="camera_screenshot":return {"content":[{"type":"image","mimeType":"image/png","data":base64.b64encode(call_api("/frame.png")).decode()}]}
        if name=="camera_state":result=call_api("/api/state")
        elif name=="camera_key":
            key=args.get("key");mode=args.get("mode","tap")
            if key not in (1,2,3,4) or mode not in ("tap","bounce","hold"):raise ValueError("Invalid key/mode")
            result=call_api("/api/command",{"command":"key","key":key,"mode":mode})
        else:result=call_api("/api/command",args)
        return {"content":[{"type":"text","text":result.decode()}]}
    if method.startswith("notifications/"):return None
    raise ValueError("Unsupported method")

def main():
    # MCP stdio is UTF-8 even when the Windows console uses a legacy code page.
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8")
    for line in sys.stdin:
        try:
            message=json.loads(line);result=handle(message)
            if "id" in message:reply={"jsonrpc":"2.0","id":message["id"],"result":result}
            else:continue
        except Exception as error:
            if 'message' not in locals() or "id" not in message:continue
            reply={"jsonrpc":"2.0","id":message["id"],"error":{"code":-32603,"message":str(error)}}
        print(json.dumps(reply,ensure_ascii=False),flush=True)

if __name__=="__main__":main()
