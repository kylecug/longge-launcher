from PIL import Image, ImageDraw
import math, sys
S=4; N=16*S
def save(img, path):
    small=img.resize((16,16), Image.LANCZOS)
    out=Image.new('P',(16,16))
    pal=[]
    for i in range(16):
        v=i*255//15; pal+= [v,v,v]
    out.putpalette(pal+[0]*(768-len(pal)))
    px=small.load(); op=out.load()
    for y in range(16):
        for x in range(16):
            op[x,y]=min(15,max(0,round(px[x,y]/17)))
    out.save(path)
def book():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    w=int(1.6*S)
    # left page
    d.line([(2*S,4*S),(7.5*S,5*S),(7.5*S,13.5*S),(2*S,12.5*S),(2*S,4*S)],fill=255,width=w,joint='curve')
    d.line([(14*S,4*S),(8.5*S,5*S),(8.5*S,13.5*S),(14*S,12.5*S),(14*S,4*S)],fill=255,width=w,joint='curve')
    for yy in (7.5,10):
        d.line([(3.8*S,yy*S-S*0.2),(6*S,yy*S+S*0.3)],fill=255,width=int(1.2*S))
        d.line([(12.2*S,yy*S-S*0.2),(10*S,yy*S+S*0.3)],fill=255,width=int(1.2*S))
    return im
def history():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    w=int(1.6*S); c=8.5*S; r=5.6*S
    d.arc([c-r,c-r,c+r,c+r],start=200,end=520-0,fill=255,width=w)
    # arrow head at start (angle 200 deg)
    a=math.radians(200); px=c+r*math.cos(a); py=c+r*math.sin(a)
    d.polygon([(px-2.6*S,py-0.6*S),(px+1.8*S,py-0.9*S),(px-0.2*S,py+3.0*S)],fill=255)
    # hands
    d.line([(c,c),(c,c-3.4*S)],fill=255,width=int(1.5*S))
    d.line([(c,c),(c+2.4*S,c+1.6*S)],fill=255,width=int(1.5*S))
    return im
save(book(), sys.argv[1]+'/manualIcon.png')
save(history(), sys.argv[1]+'/backupIcon.png')
