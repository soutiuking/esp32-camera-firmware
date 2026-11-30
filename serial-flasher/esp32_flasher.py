"""Small Chinese Windows GUI. Hardware access occurs only after Start is clicked."""
import os
from pathlib import Path
import sys

# The Espressif Python distribution stores Tk dependencies outside the DLL search path.
_dll_handles = []
if sys.platform == "win32" and not getattr(sys, "frozen", False):
    for directory in {Path(sys.base_prefix) / "DLLs", Path(sys.base_prefix) / "bin"}:
        if directory.is_dir():
            _dll_handles.append(os.add_dll_directory(str(directory)))


def run_esptool():
    # Re-enter this executable as a child process, so cancellation releases the COM port.
    import esptool
    sys.argv = [sys.argv[0], *sys.argv[2:]]
    esptool._main()


if __name__ == "__main__" and len(sys.argv) > 1 and sys.argv[1] == "--esptool":
    # A windowed PyInstaller executable has no standard streams by default.
    # Popen supplies Win32 pipe handles even if the windowed CRT has no fd 1/2.
    if sys.stdout is None or sys.stderr is None:
        import ctypes
        import msvcrt
        get_handle = ctypes.windll.kernel32.GetStdHandle
        get_handle.argtypes = [ctypes.c_ulong]
        get_handle.restype = ctypes.c_void_p
        for name, number in (("stdout", -11), ("stderr", -12)):
            if getattr(sys, name) is None:
                descriptor = msvcrt.open_osfhandle(get_handle(number), os.O_WRONLY | os.O_BINARY)
                setattr(sys, name, os.fdopen(descriptor, "w", encoding="utf-8", buffering=1))
    run_esptool()
    sys.exit(0)

import queue
import re
import subprocess
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, simpledialog, ttk
from tkinter.scrolledtext import ScrolledText
from serial.tools import list_ports
from flasher_core import (CHIPS, FREQUENCIES, MODES, SIZES, FlashPlan, Image,
                          flash_arguments, load_idf_config, parse_address)


class FlasherApp:
    def __init__(self, root):
        self.root = root
        self.root.title("ESP32 简易烧录工具")
        self.root.geometry("960x760")
        self.root.minsize(840, 690)
        self.root.configure(bg="#f3f5f9")
        self.images = []
        self.events = queue.Queue()
        self.process = None
        self.busy = False
        self.cancel_requested = False
        self.controls = []
        self.port_map = {}
        self.port = tk.StringVar()
        self.baud = tk.StringVar(value="460800")
        self.chip = tk.StringVar(value="auto")
        self.mode = tk.StringVar(value="keep")
        self.size = tk.StringVar(value="keep")
        self.frequency = tk.StringVar(value="keep")
        self.status = tk.StringVar(value="准备就绪 · 连接开发板，然后选择固件")
        self.progress_text = tk.StringVar(value="等待烧录")
        self._build_ui()
        self.refresh_ports()
        self.root.after(80, self._poll)
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    def _build_ui(self):
        style = ttk.Style()
        style.theme_use("clam")
        style.configure("TFrame", background="#f3f5f9")
        style.configure("TLabel", background="#f3f5f9", foreground="#263247", font=("Microsoft YaHei UI", 10))
        style.configure("TButton", font=("Microsoft YaHei UI", 10), padding=(12, 7))
        style.configure("TCombobox", padding=5, font=("Microsoft YaHei UI", 10))
        style.configure("Treeview", rowheight=32, font=("Microsoft YaHei UI", 10), background="white", fieldbackground="white")
        style.configure("Treeview.Heading", font=("Microsoft YaHei UI", 10, "bold"), padding=6)
        style.configure("Accent.TButton", background="#2563eb", foreground="white", font=("Microsoft YaHei UI", 11, "bold"), padding=(24, 11))
        style.map("Accent.TButton", background=[("disabled", "#a3b7d4"), ("active", "#1d4ed8")])
        style.configure("TProgressbar", background="#2563eb", troughcolor="#dfe6f0")
        frame = ttk.Frame(self.root, padding=24)
        frame.pack(fill="both", expand=True)
        ttk.Label(frame, text="ESP32 简易烧录工具", font=("Microsoft YaHei UI", 22, "bold")).pack(anchor="w")
        ttk.Label(frame, text="选择串口和固件，点击开始即可通过 USB 串口烧录。", foreground="#667085").pack(anchor="w", pady=(4, 20))

        connection = ttk.Frame(frame)
        connection.pack(fill="x")
        connection.columnconfigure(1, weight=1)
        ttk.Label(connection, text="串口").grid(row=0, column=0, padx=(0, 12))
        self.port_combo = self.combo(connection, self.port, (), width=38)
        self.port_combo.grid(row=0, column=1, sticky="ew")
        self.button(connection, "刷新", self.refresh_ports).grid(row=0, column=2, padx=(8, 20))
        ttk.Label(connection, text="速度").grid(row=0, column=3, padx=(0, 10))
        self.combo(connection, self.baud, ("115200", "230400", "460800", "921600"), width=10).grid(row=0, column=4)

        toolbar = ttk.Frame(frame)
        toolbar.pack(fill="x", pady=(22, 10))
        ttk.Label(toolbar, text="固件文件", font=("Microsoft YaHei UI", 12, "bold")).pack(side="left", padx=(0, 12))
        self.button(toolbar, "添加 bin", self.add_bin).pack(side="left", padx=(0, 7))
        self.button(toolbar, "导入烧录配置", self.import_config).pack(side="left")
        self.button(toolbar, "移除", self.remove_image).pack(side="right")
        self.button(toolbar, "修改地址", self.edit_address).pack(side="right", padx=7)
        table = ttk.Frame(frame)
        table.pack(fill="x")
        self.tree = ttk.Treeview(table, columns=("address", "name", "size"), show="headings", height=4, selectmode="browse")
        self.tree.heading("address", text="烧录地址")
        self.tree.heading("name", text="bin 文件（选中后可查看完整路径）")
        self.tree.heading("size", text="大小")
        self.tree.column("address", width=120, stretch=False)
        self.tree.column("name", width=550)
        self.tree.column("size", width=100, stretch=False, anchor="e")
        self.tree.pack(side="left", fill="x", expand=True)
        scrollbar = ttk.Scrollbar(table, command=self.tree.yview)
        scrollbar.pack(side="right", fill="y")
        self.tree.configure(yscrollcommand=scrollbar.set)
        self.tree.bind("<Double-1>", lambda event: self.edit_address())
        self.tree.bind("<<TreeviewSelect>>", self.show_path)
        self.file_path = tk.StringVar(value="可导入 ESP-IDF 的 flasher_args.json，自动填写全部文件及地址。")
        ttk.Label(frame, textvariable=self.file_path, foreground="#667085", wraplength=870).pack(anchor="w", pady=(7, 8))
        ttk.Label(frame, text="地址提示：应用 bin 通常为 0x10000；从 0 地址合并的完整固件为 0x0。以固件说明为准。", foreground="#667085", wraplength=870).pack(anchor="w")

        settings = ttk.Frame(frame)
        settings.pack(fill="x", pady=(14, 18))
        for label, variable, values, width in (("芯片", self.chip, CHIPS, 11), ("Flash 模式", self.mode, MODES, 7),
                                               ("容量", self.size, SIZES, 8), ("频率", self.frequency, FREQUENCIES, 7)):
            ttk.Label(settings, text=label).pack(side="left", padx=(0, 6))
            self.combo(settings, variable, values, width).pack(side="left", padx=(0, 16))
        ttk.Label(frame, text="auto = 自动识别芯片；keep = 保留固件参数。连接失败时，可将速度降至 115200。", foreground="#667085").pack(anchor="w", pady=(0, 14))

        actions = ttk.Frame(frame)
        actions.pack(fill="x")
        self.start_button = self.button(actions, "开始烧录", self.start, style="Accent.TButton")
        self.start_button.pack(side="left")
        self.cancel_button = ttk.Button(actions, text="取消", command=self.cancel, state="disabled")
        self.cancel_button.pack(side="left", padx=10)
        ttk.Label(actions, textvariable=self.progress_text, foreground="#667085").pack(side="right")
        self.progress = ttk.Progressbar(frame, maximum=100)
        self.progress.pack(fill="x", pady=(12, 7))
        ttk.Label(frame, textvariable=self.status, wraplength=870).pack(anchor="w", pady=(0, 10))
        self.log = ScrolledText(frame, height=7, bg="#111c30", fg="#dce6f6", insertbackground="white",
                                font=("Consolas", 10), relief="flat", padx=12, pady=10, state="disabled")
        self.log.pack(fill="both", expand=True)

    def combo(self, parent, variable, values, width=12):
        widget = ttk.Combobox(parent, textvariable=variable, values=values, state="readonly", width=width)
        self.controls.append((widget, "readonly"))
        return widget

    def button(self, parent, text, command, **kwargs):
        widget = ttk.Button(parent, text=text, command=command, **kwargs)
        self.controls.append((widget, "normal"))
        return widget

    def refresh_ports(self):
        if self.busy:
            return
        old = self.port_map.get(self.port.get())
        ports = sorted(list_ports.comports(), key=lambda p: p.device)
        self.port_map = {f"{p.device}  ·  {p.description}": p.device for p in ports}
        self.port_combo["values"] = tuple(self.port_map)
        selected = next((label for label, device in self.port_map.items() if device == old), None)
        self.port.set(selected or (next(iter(self.port_map)) if ports else ""))
        self.status.set("已找到串口，请添加固件。" if ports else "未发现串口 · 请插入开发板，检查 USB 数据线或串口驱动后点击刷新。")

    def redraw(self):
        self.tree.delete(*self.tree.get_children())
        for i, image in enumerate(self.images):
            length = image.path.stat().st_size if image.path.exists() else 0
            self.tree.insert("", "end", iid=str(i), values=(f"0x{image.address:X}", image.path.name, f"{length / 1024:,.1f} KB"))

    def show_path(self, event=None):
        selected = self.tree.selection()
        if selected:
            self.file_path.set(str(self.images[int(selected[0])].path))

    def add_bin(self):
        if self.busy:
            return
        paths = filedialog.askopenfilenames(title="选择 bin 固件", filetypes=[("BIN 固件", "*.bin")])
        for filename in paths:
            path = Path(filename).resolve()
            if any(image.path == path for image in self.images):
                continue
            address = simpledialog.askstring("烧录地址", f"{path.name}\n\n应用固件通常填 0x10000；从零地址合并的完整固件填 0x0。\n请按固件提供的地址填写：", initialvalue="0x10000", parent=self.root)
            if address is None:
                continue
            try:
                self.images.append(Image(parse_address(address), path))
            except ValueError as exc:
                messagebox.showerror("地址不正确", str(exc), parent=self.root)
        self.redraw()

    def import_config(self):
        if self.busy:
            return
        filename = filedialog.askopenfilename(title="选择 ESP-IDF 的 flasher_args.json", filetypes=[("ESP-IDF 烧录配置", "*.json")])
        if not filename:
            return
        try:
            plan = load_idf_config(Path(filename))
            self.images = list(plan.images)
            for variable, value in ((self.chip, plan.chip), (self.mode, plan.mode), (self.size, plan.size), (self.frequency, plan.frequency)):
                variable.set(value)
            self.redraw()
            self.file_path.set(str(Path(filename)))
            self.status.set(f"已导入 {len(plan.images)} 个固件，芯片 {plan.chip}；确认串口后即可烧录。")
        except (ValueError, OSError, TypeError, AttributeError) as exc:
            messagebox.showerror("导入失败", str(exc), parent=self.root)

    def edit_address(self):
        if self.busy or not self.tree.selection():
            return
        index = int(self.tree.selection()[0])
        image = self.images[index]
        value = simpledialog.askstring("修改地址", image.path.name, initialvalue=hex(image.address), parent=self.root)
        if value is not None:
            try:
                self.images[index] = Image(parse_address(value), image.path)
                self.redraw()
            except ValueError as exc:
                messagebox.showerror("地址不正确", str(exc), parent=self.root)

    def remove_image(self):
        if not self.busy and self.tree.selection():
            del self.images[int(self.tree.selection()[0])]
            self.redraw()

    def append_log(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text.rstrip() + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def start(self):
        if self.busy:
            return
        try:
            plan = FlashPlan(tuple(self.images), self.chip.get(), self.mode.get(), self.size.get(), self.frequency.get())
            args = flash_arguments(plan, self.port_map.get(self.port.get(), ""), self.baud.get())
        except (ValueError, OSError) as exc:
            messagebox.showerror("请检查烧录设置", str(exc), parent=self.root)
            return
        self.busy = True
        self.cancel_requested = False
        for widget, _ in self.controls:
            widget.configure(state="disabled")
        self.cancel_button.configure(state="normal")
        self.progress.configure(mode="indeterminate")
        self.progress.start(12)
        self.progress_text.set("正在连接…")
        self.status.set("正在连接开发板 · 若一直 Connecting，请按住 BOOT，短按 RESET / EN，再松开 BOOT。")
        self.append_log("\n—— 开始烧录 ——")
        self.append_log(f"串口：{self.port_map[self.port.get()]}，速度：{self.baud.get()}，芯片：{plan.chip}")
        for image in plan.images:
            self.append_log(f"{hex(image.address)}  {image.path}")
        threading.Thread(target=self._worker, args=(args,), daemon=True).start()

    def _worker(self, args):
        command = [sys.executable]
        if not getattr(sys, "frozen", False):
            command.extend(("-u", str(Path(__file__).resolve())))
        command.extend(("--esptool", *args))
        environment = dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUNBUFFERED="1")
        try:
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       encoding="utf-8", errors="replace", env=environment,
                                       creationflags=subprocess.CREATE_NO_WINDOW if sys.platform == "win32" else 0)
            self.process = process
            if self.cancel_requested:
                process.terminate()
            with process.stdout:
                for line in process.stdout:
                    self.events.put(("log", line))
            code = process.wait()
            self.events.put(("done", code))
        except Exception as exc:
            self.events.put(("log", f"启动失败：{exc}"))
            self.events.put(("done", -1))
        finally:
            self.process = None

    def _poll(self):
        for _ in range(150):
            try:
                kind, value = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "log":
                self.append_log(value)
                match = re.search(r"Writing at .*?\(\s*(\d+)\s*%\)", value)
                if match:
                    self.progress.stop()
                    self.progress.configure(mode="determinate", value=int(match[1]))
                    self.progress_text.set(f"当前文件 {match[1]}%")
                    self.status.set("正在写入固件，请保持 USB 连接…")
                if "Hash of data verified" in value:
                    self.progress_text.set("当前文件校验通过")
            elif kind == "done":
                self.finish(value)
        self.root.after(80, self._poll)

    def finish(self, code):
        self.progress.stop()
        self.progress.configure(mode="determinate", value=100 if code == 0 and not self.cancel_requested else 0)
        self.busy = False
        for widget, state in self.controls:
            widget.configure(state=state)
        self.cancel_button.configure(state="disabled")
        if self.cancel_requested:
            self.progress_text.set("已取消")
            self.status.set("烧录已取消 · 固件可能未完整写入，请重新烧录后再使用。")
        elif code == 0:
            self.progress_text.set("烧录成功 ✓")
            self.status.set("烧录成功，数据校验通过 · 已请求开发板重启；若未启动，可短按 RESET / EN。")
        else:
            self.progress_text.set("烧录失败")
            self.status.set("烧录失败 · 查看下方日志；关闭占用串口的软件，或按住 BOOT 后重试，也可降速至 115200。")

    def cancel(self):
        if not self.busy:
            return
        self.cancel_requested = True
        self.cancel_button.configure(state="disabled")
        self.status.set("正在取消并释放串口…")
        process = self.process
        if process is not None and process.poll() is None:
            try:
                process.terminate()
            except OSError:
                pass

    def close(self):
        if self.busy:
            if not messagebox.askyesno("退出烧录工具", "烧录尚未结束。现在退出会中断写入，确定退出吗？", parent=self.root):
                return
            self.cancel()
            self.root.after(100, self._close_when_stopped)
        else:
            self.root.destroy()

    def _close_when_stopped(self):
        if self.busy:
            self.root.after(100, self._close_when_stopped)
        else:
            self.root.destroy()


def main():
    if sys.platform == "win32":
        import ctypes
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    root = tk.Tk()
    FlasherApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
