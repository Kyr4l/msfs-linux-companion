# Puts the four rendered sprites (gen_game_sprites.py) and their inventory icons on the sheet Content/Items/links.png.
# The places match the sourcerects in Content/Items/Links.xml.
#   python3 sheet.py <folder with the PNGs> <links.png to write>
import sys
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
PLACES = {'mcdulink': (0, 0, 720), 'fculink': (300, 0, 784), 'tcasunit': (300, 256, 848), 'linkremote': (564, 256, 912)}
sheet = Image.new('RGBA', (1024, 704), (0, 0, 0, 0))
for name, (x, y, ix) in PLACES.items():
    im = Image.open(f'{src}/{name}.png').convert('RGBA')
    sheet.alpha_composite(im, (x, y))
    icon = im.copy()
    icon.thumbnail((60, 60), Image.LANCZOS)  # a 2 px margin in the 64 px slot
    sheet.alpha_composite(icon, (ix + (64 - icon.width) // 2, 640 + (64 - icon.height) // 2))
sheet.save(out)
