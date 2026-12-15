from PIL import Image, ImageDraw
import colorsys, sys
names = sys.argv[1:]
for i,n in enumerate(names):
    im = Image.new('RGB',(32,32),(255,255,255))
    d = ImageDraw.Draw(im)
    h = i/len(names)
    c1 = tuple(int(v*255) for v in colorsys.hsv_to_rgb(h,0.7,0.9))
    c2 = tuple(int(v*255) for v in colorsys.hsv_to_rgb((h+0.5)%1,0.6,0.7))
    d.rectangle([0,0,31,31],fill=c1)
    d.ellipse([6,6,25,25],fill=c2)
    d.rectangle([12+i%5,3,19,28],fill=(255,255,255))
    im = im.quantize(16)
    im.save(f'/home/user/emu/icons/{i}.bmp')
