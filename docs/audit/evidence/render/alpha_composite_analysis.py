
from PIL import Image, ImageDraw
import numpy as np
def over_white(p):
    im = Image.open(p).convert('RGBA')
    bg = Image.new('RGBA', im.size, (255,255,255,255))
    return Image.alpha_composite(bg, im).convert('RGB')
orig = Image.open('/home/theking1x/Projetos IA/Ichnnos/tests/data/cursor_ai_real.jpeg').convert('RGB').resize((704,384))
mono_i = over_white('/tmp/a1/cursor-mono.png').resize((704,384))
mono_c = Image.open('/tmp/a1/cursor-mono-ref.png').convert('RGB')
col_i = over_white('/tmp/a1/cursor-color2.png').resize((704,384))
col_c = Image.open('/tmp/a1/cursor-color2-ref.png').convert('RGB')
W,H = 704,384
canvas = Image.new('RGB',(W*4+50, H+30),'white')
d = ImageDraw.Draw(canvas)
labels = ['original','mono ichnos','mono cairosvg','color ichnos']
canvas.paste(orig,(0,30)); canvas.paste(mono_i,(W+15,30)); canvas.paste(mono_c,(2*W+30,30)); canvas.paste(col_i,(3*W+45,30))
for i,l in enumerate(labels): d.text((i*(W+15)+8,8), l, fill='black')
canvas.save('/tmp/a1/cursor-final-compare.png')
# numeric: fraction of black pixels
for name, im in [('orig',orig),('mono_ichnos',mono_i),('mono_cairo',mono_c),('color_ichnos',col_i),('color_cairo',col_c)]:
    arr = np.array(im.convert('L'))
    print(name, 'dark frac=%.4f' % ((arr<128).mean()))
