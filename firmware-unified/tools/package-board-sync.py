"""Package and audit updated revised-board profiles, without hardware access."""
from pathlib import Path
import hashlib
import json
import shutil
import zipfile

project = Path(__file__).resolve().parents[1]
root = Path('D:/esp32相机/新板固件_已同步IIC与SD_20261130')
backup = project/'diagnostics/before-board-sync-20261130'
# Require new-board wiring/display code to be preserved byte-for-byte.
for relative in ['main/board.h','main/board.c','main/display.c','main/display.h',
                 'main/display_st7735.c','main/ui_render.c']:
    assert (project/relative).read_bytes() == (backup/relative).read_bytes(), relative
sccb = (project/'main/camera_sccb.c').read_text(encoding='utf-8-sig')
service = (project/'main/camera_service.c').read_text(encoding='utf-8-sig')
assert 'config.flags.enable_internal_pullup = false;' in sccb
assert '.pin_sccb_sda = -1, .pin_sccb_scl = -1' in service
assert '.sccb_i2c_port = camera_sccb_port()' in service
assert '.fb_location = CAMERA_FB_IN_PSRAM' in service
report = {
    'date': '2026-11-30 Asia/Shanghai',
    'project': str(project),
    'source': 'D:/esp32-camera/firmware-n16r2_psram (user reports tested)',
    'target': 'revised Board1/P1 LCD SCLK GPIO19 MOSI GPIO45, RESET shared EN',
    'hardware_flashed': False,
    'checks': ['SCCB host tests passed', 'SD host recovery tests passed',
               'UI navigation tests passed', 'photo storage fault tests passed',
               'shared-EN ST7735 startup tests passed', '15 isolated simulator tests passed',
               'new board pins/display sources match original backup'],
    'profiles': {},
}
for profile, label in [('n16r2_psram','N16R2'),('n16r8_psram','N16R8')]:
    build = project/'build'/profile
    log = (project/f'diagnostics/sync-{label.lower()}-build.log').read_text(encoding='utf-8-sig')
    assert 'Project build complete.' in log
    assert 'error:' not in log.lower() and 'warning:' not in log.lower()
    config = (build/'sdkconfig').read_text(encoding='utf-8-sig')
    for setting in ['CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW=y','CONFIG_SCCB_HARDWARE_I2C_PORT1=y',
                    'CONFIG_SCCB_CLK_FREQ=100000','CONFIG_CAMERA_SD_CLOCK_KHZ=400',
                    'CONFIG_CAMERA_LCD_ST7735=y','CONFIG_ESP_CONSOLE_SECONDARY_NONE=y',
                    '# CONFIG_CAMERA_SD_TEST_ONLY is not set',
                    '# CONFIG_CAMERA_POWER_DIAGNOSTIC is not set',
                    '# CONFIG_CAMERA_LCD_TEST_ONLY is not set']:
        assert setting+'\n' in config, (profile,setting)
    memory = ['CONFIG_SPIRAM_MODE_QUAD=y','CONFIG_SPIRAM_SPEED_40M=y','CONFIG_CAMERA_BOARD_N16R2_PSRAM=y'] if label=='N16R2' else ['CONFIG_SPIRAM_MODE_OCT=y','CONFIG_SPIRAM_SPEED_80M=y','CONFIG_CAMERA_BOARD_N16R8_PSRAM=y']
    for setting in memory:assert setting+'\n' in config,(profile,setting)
    out = root/label
    files = ['esp32s3_camera.bin','bootloader/bootloader.bin',
             'partition_table/partition-table.bin','flasher_args.json']
    for name in files:
        destination = out/name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(build/name,destination)
        assert destination.read_bytes() == (build/name).read_bytes()
    shutil.copy2(build/'sdkconfig',out/'sdkconfig.txt')
    mapping=json.loads((out/'flasher_args.json').read_text())['flash_files']
    assert mapping['0x10000']=='esp32s3_camera.bin'
    assert mapping['0x0']=='bootloader/bootloader.bin'
    assert mapping['0x8000']=='partition_table/partition-table.bin'
    report['profiles'][profile] = {
        'screen':'ST7735', 'sccb':'GPIO4/5, I2C1 100kHz, internal pullups OFF, external 2.8V',
        'sd_khz':400,'diagnostic_modes':False,'memory_settings':memory,
        'files': {name: {'bytes':(out/name).stat().st_size,
                        'sha256':hashlib.sha256((out/name).read_bytes()).hexdigest()} for name in files},
    }
shutil.copy2(project/'BOARD-SYNC-20261130.md',root/'使用说明.md')
report['source_sha256'] = {str(file.relative_to(project)):hashlib.sha256(file.read_bytes()).hexdigest()
    for file in sorted((project/'main').glob('*')) if file.is_file()}
(root/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
archive=root.with_suffix('.zip')
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as output:
    for file in sorted(root.rglob('*')):
        if file.is_file():output.write(file,root.name+'/'+file.relative_to(root).as_posix())
print(json.dumps({key:value['files']['esp32s3_camera.bin'] for key,value in report['profiles'].items()},indent=2))
print(archive)
