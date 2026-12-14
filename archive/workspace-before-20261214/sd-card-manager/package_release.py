from pathlib import Path
import hashlib
import json
import zipfile
root = Path('D:/esp32相机/相机排查与读卡工具_20261130')
report = {
    'date': '2026-11-30 Asia/Shanghai',
    'supply': '3.3 V, current limit 0.4 A, directly into board 3.3 V net',
    'voltage_drop_root_cause': 'not confirmed; PSU actual current and CC/CV still needed',
    'checks': ['12 direct-card file tests passed', 'packaged EXE opened and previewed isolated images',
               'packaged EXE normal launch leaves drive unselected', 'power isolation firmware build passed',
               'normal firmware build passed; power diagnostic disabled by default'],
    'physical_card_written': False,
    'board_flashed': False,
    'files': {},
}
for file in sorted(root.iterdir()):
    if file.is_file() and file.name != 'verification.json':
        report['files'][file.name] = {'bytes': file.stat().st_size,
            'sha256': hashlib.sha256(file.read_bytes()).hexdigest()}
(root/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
archive = root.with_suffix('.zip')
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as output:
    for file in sorted(root.iterdir()):
        if file.is_file():output.write(file,root.name+'/'+file.name)
print(str(archive))
print('ZIP bytes:', archive.stat().st_size)
print('EXE bytes:', (root/'SD卡图片管理工具.exe').stat().st_size)
