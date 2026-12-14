from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
base = Path('D:/esp32相机')
source = Image.open(base/'tmp/pdfs/schematic.png').convert('RGB')
w,h=source.size
power=source.crop((int(w*.334),int(h*.017),int(w*.987),int(h*.234)))
fpc=source.crop((int(w*.022),int(h*.258),int(w*.388),int(h*.757)))
power.thumbnail((1520,520))
fpc.thumbnail((760,920))
fontpath='C:/Windows/Fonts/msyh.ttc'
font=ImageFont.truetype(fontpath,30)
small=ImageFont.truetype(fontpath,24)
canvas=Image.new('RGB',(1600,1460),'#f7f8fa')
d=ImageDraw.Draw(canvas)
d.text((35,25),'旧板供电测点 · 按 3.3 V 网络直接供电排查',font=font,fill='#18394d')
d.text((35,75),'先断电插好摄像头，再上电；记录数字电源 CC/CV 与实际电流。',font=small,fill='#435766')
canvas.paste(power,(35,125))
y=145+power.height
d.line((35,y,1560,y),fill='#bbc9d1',width=2)
d.text((35,y+18),'摄像头接口与供电脚',font=font,fill='#18394d')
canvas.paste(fpc,(35,y+75))
x=820; ty=y+85
lines=[
'① 主电源：板上 3.3 V 与电源端同时量',
'    电源 CC 且到 0.4 A → 先查限流/负载',
'    电源 CV 但板上低 → 查线缆/焊点压降',
'',
'② U3 输出 → 2.8 V',
'    FPC 第 4、11 脚；R11/R12 电源端',
'',
'③ U4 输出 → 1.5 V',
'    FPC 第 10 脚',
'',
'④ FPC 第 23 脚：主板接 3.3 V',
'    摄像头参考资料标 NC，需核对实物型号',
'',
'⑤ RESET 共用 MCU EN；PWDN 硬件下拉',
'    软件不能单独切断摄像头电源',
'',
'POWER A：无 XCLK / SCCB / SD / Wi-Fi',
'POWER B：按 K4，摄像头仅启动一次',
'',
'持续 1.7 V 时先检查电气连接，',
'不要靠增加代码延时或直接提高限流试探。']
for text in lines:
    d.text((x,ty),text,font=small,fill='#30495c');ty+=35
out=base/'相机排查与读卡工具_20261130/供电测点.png'
canvas.save(out)
print(out)
