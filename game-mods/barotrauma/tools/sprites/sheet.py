# Puts the four rendered sprites (gen_game_sprites.py) and their inventory icons on the sheet Content/Items/links.png.
# The places match the sourcerects in Content/Items/Links.xml.
#   python3 sheet.py <folder with the PNGs> <links.png to write> [<ecam.png to write>]
# ecam.png (640 x 512): the ECAM at 0,0 (300 x 504), its speaker at 304,0 (224 x 164), their icons at 304,448 and 368,448.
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

if len(sys.argv) > 3:
    sheet = Image.new('RGBA', (640, 512), (0, 0, 0, 0))
    for name, (x, y, ix, iy) in {'ecam': (0, 0, 304, 448), 'ecamspeaker': (304, 0, 368, 448)}.items():
        im = Image.open(f'{src}/{name}.png').convert('RGBA')
        sheet.alpha_composite(im, (x, y))
        icon = im.copy()
        icon.thumbnail((60, 60), Image.LANCZOS)
        sheet.alpha_composite(icon, (ix + (64 - icon.width) // 2, iy + (64 - icon.height) // 2))
    sheet.save(sys.argv[3])
