"""Windows reader-based SD photo manager; no connection to an ESP32 is required."""
from __future__ import annotations
import os
from pathlib import Path
import sys

_dll_handles = []
if os.name == 'nt' and not getattr(sys, 'frozen', False):
    for path in {Path(sys.base_prefix) / 'DLLs', Path(sys.base_prefix) / 'bin'}:
        if path.is_dir():
            _dll_handles.append(os.add_dll_directory(str(path)))

import argparse
import queue
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from PIL import Image, ImageOps, ImageTk
from card_core import (Volume, Photo, volumes, card_root, list_photos,
                       import_images, export_photos, MAX_FILE)


def size_label(value):
    for unit in ('B', 'KB', 'MB', 'GB', 'TB'):
        if value < 1024 or unit == 'TB':
            return f'{value:.1f} {unit}'
        value /= 1024


class App(tk.Tk):
    def __init__(self, demo_root=None):
        super().__init__()
        self.title('ESP32 相机 · SD 卡图片管理')
        self.geometry('1160x750')
        self.minsize(940, 650)
        self.configure(bg='#eef2f5')
        self.root_path = None
        self.target_volume = None
        self.photos = []
        self.volume_map = {}
        self.messages = queue.Queue()
        self.cancelled = threading.Event()
        self.busy = False
        self.preview_image = None
        self.style = ttk.Style(self)
        self.style.theme_use('clam')
        self.style.configure('.', font=('Microsoft YaHei UI', 10))
        self.style.configure('TFrame', background='#eef2f5')
        self.style.configure('TLabel', background='#eef2f5', foreground='#243447')
        self.style.configure('Title.TLabel', font=('Microsoft YaHei UI', 22, 'bold'))
        self.style.configure('Sub.TLabel', foreground='#5f7183')
        self.style.configure('TButton', padding=(12, 8))
        self.style.configure('Accent.TButton', background='#146a77', foreground='white')
        self.style.configure('Treeview', rowheight=31, background='white', fieldbackground='white')
        self.style.configure('Treeview.Heading', font=('Microsoft YaHei UI', 10, 'bold'), padding=8)
        self.build_ui()
        self.refresh_volumes()
        self.protocol('WM_DELETE_WINDOW', self.close)
        self.after(80, self.drain)
        if demo_root:
            self.root_path = card_root(demo_root)
            self.target_volume = Volume(self.root_path, '界面验证目录', 'FAT32（模拟）', True, 0, 0)
            self.drive.set(f'界面验证目录 · {self.root_path}')
            self.disk_text.set('界面验证 · 使用临时文件夹，不访问实际 SD 卡')
            self.scan()

    def build_ui(self):
        shell = ttk.Frame(self, padding=18)
        shell.pack(fill='both', expand=True)
        ttk.Label(shell, text='存储卡图片管理', style='Title.TLabel').pack(anchor='w')
        ttk.Label(shell, text='通过电脑读卡器直接写入、预览和导出图片，无需连接相机。', style='Sub.TLabel').pack(anchor='w', pady=(5, 18))
        top = ttk.Frame(shell)
        top.pack(fill='x')
        ttk.Label(top, text='存储卡盘符').pack(side='left', padx=(0, 10))
        self.drive = tk.StringVar()
        self.drives = ttk.Combobox(top, textvariable=self.drive, state='readonly', width=55)
        self.drives.pack(side='left', fill='x', expand=True)
        self.refresh_button = ttk.Button(top, text='刷新盘符', command=self.refresh_volumes)
        self.refresh_button.pack(side='left', padx=8)
        self.open_button = ttk.Button(top, text='打开存储卡', command=self.open_card, style='Accent.TButton')
        self.open_button.pack(side='left')
        self.disk_text = tk.StringVar(value='先插入读卡器，再明确选择 SD 卡盘符。')
        ttk.Label(shell, textvariable=self.disk_text, style='Sub.TLabel', wraplength=1050).pack(anchor='w', pady=(10, 16))
        tools = ttk.Frame(shell)
        tools.pack(fill='x')
        self.mode = tk.StringVar(value='相机兼容 · 320 × 240')
        self.mode_picker = ttk.Combobox(tools, textvariable=self.mode, state='readonly', width=26,
            values=['相机兼容 · 320 × 240', '相机兼容 · 640 × 480', '相机兼容 · 1600 × 1200', '保留原始 JPEG 字节'])
        self.mode_picker.pack(side='left')
        self.import_button = ttk.Button(tools, text='＋ 写入图片到 SD 卡', command=self.import_files, style='Accent.TButton')
        self.import_button.pack(side='left', padx=10)
        self.scan_button = ttk.Button(tools, text='刷新图片', command=self.scan)
        self.scan_button.pack(side='left')
        self.export_button = ttk.Button(tools, text='导出所选到电脑', command=self.export_files)
        self.export_button.pack(side='left', padx=10)
        self.cancel_button = ttk.Button(tools, text='停止任务', command=self.cancelled.set, state='disabled')
        self.cancel_button.pack(side='right')
        ttk.Label(shell, text='兼容模式会转为普通 JPEG，并按相机目录编号保存；已有图片不会被覆盖。', style='Sub.TLabel').pack(anchor='w', pady=(10, 15))
        center = ttk.Panedwindow(shell, orient='horizontal')
        center.pack(fill='both', expand=True)
        table = ttk.Frame(center)
        self.tree = ttk.Treeview(table, columns=('name', 'size', 'compat'), show='headings', selectmode='extended', height=8)
        self.tree.heading('name', text='DCIM 内的图片路径')
        self.tree.heading('size', text='大小')
        self.tree.heading('compat', text='相机目录')
        self.tree.column('name', width=365)
        self.tree.column('size', width=90, anchor='e')
        self.tree.column('compat', width=95, anchor='center')
        scroll = ttk.Scrollbar(table, orient='vertical', command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.pack(side='left', fill='both', expand=True)
        scroll.pack(side='right', fill='y')
        self.tree.bind('<<TreeviewSelect>>', self.show_selected)
        center.add(table, weight=3)
        right = ttk.Frame(center, padding=(18, 0, 0, 0))
        ttk.Label(right, text='图片预览', font=('Microsoft YaHei UI', 12, 'bold')).pack(anchor='w')
        self.preview = tk.Label(right, text='打开存储卡后选择一张图片', bg='#dfe6eb', fg='#5f7183', width=38, height=10)
        self.preview.pack(fill='both', expand=True, pady=(10, 10))
        self.photo_text = tk.StringVar(value='支持 JPG / JPEG / PNG / BMP / WebP 导入')
        ttk.Label(right, textvariable=self.photo_text, wraplength=310, style='Sub.TLabel').pack(anchor='w')
        center.add(right, weight=2)
        lower = ttk.Frame(shell)
        lower.pack(fill='x', pady=(15, 6))
        self.progress = ttk.Progressbar(lower, mode='determinate')
        self.progress.pack(side='left', fill='x', expand=True)
        self.count = tk.StringVar(value='0 张图片')
        ttk.Label(lower, textvariable=self.count).pack(side='right', padx=(15, 0))
        self.status = tk.StringVar(value='就绪 · 写入后将自动回读校验')
        ttk.Label(shell, textvariable=self.status, wraplength=1050).pack(anchor='w')
        self.history = tk.Text(shell, height=3, bg='#f8fafb', fg='#445466', relief='flat', font=('Microsoft YaHei UI', 9), state='disabled')
        self.history.pack(fill='x', pady=(8, 8))
        ttk.Label(shell, text='完成后请在 Windows 中安全弹出存储卡，再插回已断电的相机。', style='Sub.TLabel').pack(anchor='w')

    def log(self, text):
        self.status.set(text)
        self.history.configure(state='normal')
        self.history.insert('end', text + '\n')
        self.history.see('end')
        self.history.configure(state='disabled')

    def refresh_volumes(self):
        if self.busy:
            return
        self.volume_map = {}
        for volume in volumes():
            label = f'{volume.root}  {volume.label}  / {volume.filesystem} / {size_label(volume.total)}' + (' / 可移动' if volume.removable else '')
            self.volume_map[label] = volume
        self.drives['values'] = list(self.volume_map)
        if not self.volume_map:
            self.log('未发现可读盘符，请插入 SD 读卡器后刷新。')

    def open_card(self):
        volume = self.volume_map.get(self.drive.get())
        if not volume:
            return messagebox.showinfo('选择存储卡', '请先选择 SD 卡对应的盘符。', parent=self)
        try:
            root = card_root(volume.root)
            system = Path(os.environ.get('SystemDrive', 'C:') + '\\').resolve()
            if root == system:
                raise ValueError('这是 Windows 系统盘，请选择 SD 卡盘符。')
        except (OSError, ValueError) as error:
            return messagebox.showerror('无法打开', str(error), parent=self)
        self.root_path, self.target_volume = root, volume
        self.disk_text.set(f'当前目标：{root}    {volume.label}    {volume.filesystem}    可用 {size_label(volume.free)} / {size_label(volume.total)}')
        self.scan()

    def run_task(self, function, finished):
        if self.busy:
            return
        self.busy = True
        self.cancelled.clear()
        for button in (self.refresh_button, self.open_button, self.import_button, self.scan_button, self.export_button):
            button.configure(state='disabled')
        self.drives.configure(state='disabled')
        self.mode_picker.configure(state='disabled')
        self.cancel_button.configure(state='normal')
        def worker():
            try:
                result = function()
                self.messages.put(('done', finished, result))
            except Exception as error:
                self.messages.put(('failure', str(error)))
        threading.Thread(target=worker, daemon=True).start()

    def notify(self, index, total, text):
        self.messages.put(('progress', index, total, text))

    def unlock(self):
        self.busy = False
        for button in (self.refresh_button, self.open_button, self.import_button, self.scan_button, self.export_button):
            button.configure(state='normal')
        self.drives.configure(state='readonly')
        self.mode_picker.configure(state='readonly')
        self.cancel_button.configure(state='disabled')

    def drain(self):
        try:
            while True:
                item = self.messages.get_nowait()
                if item[0] == 'progress':
                    _, index, total, text = item
                    self.progress['value'] = 100 * index / max(1, total)
                    self.log(text)
                elif item[0] == 'done':
                    self.unlock()
                    item[1](item[2])
                elif item[0] == 'failure':
                    self.unlock()
                    self.log('任务失败：' + item[1])
                    messagebox.showerror('任务失败', item[1], parent=self)
        except queue.Empty:
            pass
        self.after(80, self.drain)

    def scan(self):
        if not self.root_path or self.busy:
            return
        root = self.root_path
        self.log('正在读取 DCIM 图片目录…')
        self.run_task(lambda: list_photos(root, self.cancelled.is_set), self.render_list)

    def render_list(self, photos):
        self.photos = photos
        self.tree.delete(*self.tree.get_children())
        for index, photo in enumerate(photos):
            self.tree.insert('', 'end', iid=str(index), values=(photo.relative.removeprefix('DCIM/'), size_label(photo.size), '可识别' if photo.compatible_name else '其他目录'))
        self.count.set(f'{len(photos)} 张图片')
        self.log(f'已读取 {len(photos)} 张图片。按 Ctrl / Shift 可选择多张导出。')
        if photos:
            self.tree.selection_set('0')
        else:
            self.preview.configure(image='', text='卡中还没有图片，可以点击“写入图片到 SD 卡”。')
            self.photo_text.set('图片将保存在 DCIM/SESSION_xxxxxx/ 中。')

    def show_selected(self, event=None):
        selection = self.tree.selection()
        if not selection:
            return
        photo = self.photos[int(selection[0])]
        try:
            if photo.path.stat().st_size > MAX_FILE:
                raise ValueError('图片超过 32 MB，不加载预览')
            with Image.open(photo.path) as original:
                dimensions = original.size
                original.draft('RGB', (450, 380))
                image = ImageOps.exif_transpose(original).convert('RGB')
                image.thumbnail((max(260, self.preview.winfo_width() - 12), max(180, self.preview.winfo_height() - 12)), Image.Resampling.LANCZOS)
            self.preview_image = ImageTk.PhotoImage(image)
            self.preview.configure(image=self.preview_image, text='', width=1, height=1)
            self.photo_text.set(f'{dimensions[0]} × {dimensions[1]}  ·  {size_label(photo.size)}\n{photo.relative}')
        except (OSError, ValueError, Image.DecompressionBombError) as error:
            self.preview.configure(image='', text='无法预览这张图片')
            self.photo_text.set(str(error))

    def import_files(self):
        if not self.root_path:
            return messagebox.showinfo('尚未打开卡', '请先选择盘符并打开存储卡。', parent=self)
        if self.target_volume and self.target_volume.filesystem not in ('FAT32', 'FAT32（模拟）'):
            return messagebox.showinfo('相机使用 FAT32', '当前盘符不是 FAT32，可浏览和导出。请确认选择了正确的 SD 卡；本工具不格式化磁盘。', parent=self)
        files = filedialog.askopenfilenames(title='选择写入 SD 卡的图片', filetypes=[('图片', '*.jpg *.jpeg *.png *.bmp *.webp'), ('所有文件', '*.*')], parent=self)
        if not files:
            return
        sizes = {'相机兼容 · 320 × 240': (320, 240), '相机兼容 · 640 × 480': (640, 480), '相机兼容 · 1600 × 1200': (1600, 1200), '保留原始 JPEG 字节': None}
        box = sizes[self.mode.get()]
        if not messagebox.askyesno('确认写入目标', f'将 {len(files)} 张图片写入：\n\n{self.root_path}\n\n{self.mode.get()}\n\n使用新批次目录，已有图片不会被覆盖。', parent=self):
            return
        root = self.root_path
        self.progress['value'] = 0
        self.run_task(lambda: import_images(root, list(map(Path, files)), box, self.notify, self.cancelled.is_set), self.transferred)

    def export_files(self):
        selected = [self.photos[int(i)] for i in self.tree.selection()]
        if not selected:
            return messagebox.showinfo('选择图片', '请先在列表选择要导出的图片。', parent=self)
        destination = filedialog.askdirectory(title='选择电脑上的导出目录', parent=self)
        if not destination:
            return
        root = self.root_path
        self.progress['value'] = 0
        self.run_task(lambda: export_photos(root, selected, Path(destination), self.notify, self.cancelled.is_set), self.transferred)

    def transferred(self, result):
        files, errors = result
        text = f'任务{"已停止" if self.cancelled.is_set() else "完成"}：成功 {len(files)} 张，失败 {len(errors)} 张。'
        self.log(text)
        if errors:
            messagebox.showwarning('部分文件未完成', text + '\n\n' + '\n'.join(errors[:8]), parent=self)
        else:
            messagebox.showinfo('文件传输', text + '\n写入后已完成字节回读校验，请安全弹出存储卡。', parent=self)
        self.scan()

    def close(self):
        if self.busy:
            self.cancelled.set()
            messagebox.showinfo('正在结束任务', '已请求停止，将完成当前文件并清理临时文件。任务结束后可关闭窗口。', parent=self)
            return
        self.destroy()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--demo-root', type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    App(args.demo_root).mainloop()


if __name__ == '__main__':
    main()
