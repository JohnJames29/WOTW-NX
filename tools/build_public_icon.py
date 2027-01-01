#!/usr/bin/env python3
"""Encode the provided square cover as the Switch JPEG and Windows ICO."""
from pathlib import Path
from PIL import Image
ROOT = Path(__file__).resolve().parents[1]

def main():
    image = Image.open(ROOT / 'assets/public_icon_source.png').convert('RGB')
    if image.width != image.height:
        raise ValueError('Use a square source so no padding or cropping is needed.')
    icon = image.resize((256, 256), Image.Resampling.LANCZOS)
    icon.save(ROOT / 'assets/public_icon.jpg', quality=95, optimize=True, subsampling=0)
    icon.save(ROOT / 'assets/windows_setup.ico', sizes=[(n, n) for n in (16,24,32,48,64,128,256)])
    print('Encoded the square cover without side padding.')

if __name__ == '__main__':
    main()
