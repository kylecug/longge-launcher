from PIL import Image, ImageDraw, ImageFont
import sys
out=sys.argv[1]
try:
    F=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',40); f=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',22)
except Exception:
    F=f=ImageFont.load_default()
cols=[(220,40,40),(40,120,220),(40,170,90)]
for i in range(3):
    im=Image.new('RGB',(512,384),(250,248,240)); d=ImageDraw.Draw(im)
    d.rectangle([0,0,512,70],fill=cols[i]); d.text((20,12),'Instruction Booklet',font=F,fill='white')
    d.text((20,100),'Page %d of 3'%(i+1),font=F,fill=(30,30,30))
    for k in range(6): d.rectangle([20,170+k*32,20+400-(k*37)%160,186+k*32],fill=(200,200,200))
    d.text((360,340),'p.%d'%(i+1),font=f,fill=(90,90,90))
    im.save('%s/page%d.png'%(out,i+1)) if i!=1 else im.save('%s/page%d.jpg'%(out,i+1),quality=88)
