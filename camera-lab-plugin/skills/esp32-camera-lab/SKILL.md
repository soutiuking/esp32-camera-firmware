---
name: esp32-camera-lab
description: Test one selected camera firmware UI and virtual card through the local simulator. Does not validate physical GPIO or display timing.
---

Use the actual source repository at `D:/esp32-camera`. Select exactly one firmware directory: `firmware/new/R8`, `firmware/new/R2`, `firmware/old/R2`, or `firmware/old/R8`. Read only that project's AGENTS.md and the module required by the task. No unified firmware directory remains active.

Set `CAMERA_FIRMWARE_ROOT` explicitly before using `simulator/lab.py` or `simulator/test_lab.py`; current R8 work uses `D:/esp32-camera/firmware/new/R8`. Use the bundled Python at `C:/Users/Lenovo/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe`.

Start or reuse `python simulator/lab.py start`, then open http://127.0.0.1:8765/lab. Prefer the camera_state, camera_key, camera_environment and camera_screenshot MCP tools when available. K4 shoots/confirms; K1 returns, K2 previous, K3 next. Read the selected firmware's debounce settings rather than assuming every project uses the same threshold.

After shared UI/storage changes run simulator/test_lab.py with the selected source root. Tests use temporary cards; preserve the user's settings and photos. Rebuild the native DLL only when its source changed, stopping only the matching simulator process if it holds the DLL.

The simulator is not an electrical or timing emulator. For physical four-key testing on new R8, use that project's KEY-TEST.md and `tools/build.ps1 -KeyTest`. Build a normal firmware only from its own project. Do not modify other board generations without the user's request.
