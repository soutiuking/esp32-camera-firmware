from pathlib import Path
from PIL import Image, ImageDraw
from card_core import import_images
base = Path(__file__).resolve().parent/'qa'
base.mkdir(exist_ok=True)
card = base/'card'
card.mkdir(exist_ok=True)
for number, color in enumerate(['#345e79', '#ab6842', '#598069'], 1):
    image = Image.new('RGB', (640, 480), color)
    draw = ImageDraw.Draw(image)
    draw.rectangle((45, 45, 595, 435), outline='#efead6', width=4)
    draw.ellipse((220, 100, 420, 300), fill='#e5d6ab')
    draw.text((210, 350), f'ESP32-S3 / TEST {number}', fill='white', font_size=25)
    path = base/f'test_{number}.png'
    image.save(path)
if not (card/'DCIM').exists():
    print(import_images(card, list(base.glob('test_*.png')), (320, 240)))
print(card)
