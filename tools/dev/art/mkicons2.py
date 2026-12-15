from PIL import Image, ImageDraw
import math, sys
exec(open(__import__('os').path.join(__import__('os').path.dirname(__file__), 'mkicons.py')).read().split('def book')[0])
def cart():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    w=int(1.5*S)
    # GBA cart: wide body with a notch on top, label window
    d.rounded_rectangle([2*S,4*S,14*S,13.5*S],radius=1.6*S,outline=255,width=w)
    d.rectangle([4.5*S,2.5*S,11.5*S,4.6*S],fill=255)
    d.rounded_rectangle([4.6*S,6.6*S,11.4*S,10.8*S],radius=0.8*S,fill=255)
    return im
def screens():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    w=int(1.4*S)
    d.rounded_rectangle([3*S,1.6*S,13*S,7*S],radius=0.9*S,outline=255,width=w)
    d.rounded_rectangle([3*S,9*S,13*S,14.4*S],radius=0.9*S,fill=255)
    return im
def moon():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    c=8*S; r=6*S
    d.ellipse([c-r,c-r,c+r,c+r],fill=255)
    d.ellipse([c-r+4.2*S,c-r-1.8*S,c+r+4.2*S,c+r-1.8*S],fill=0)
    # a small star
    d.polygon([(12.5*S,8.6*S),(13.1*S,10.1*S),(14.6*S,10.7*S),(13.1*S,11.3*S),(12.5*S,12.8*S),(11.9*S,11.3*S),(10.4*S,10.7*S),(11.9*S,10.1*S)],fill=255)
    return im
def sparkle():
    im=Image.new('L',(N,N),0); d=ImageDraw.Draw(im)
    def star(cx,cy,r,k):
        pts=[]
        for i in range(8):
            a=math.radians(i*45-90); rr=r if i%2==0 else r*k
            pts.append(((cx+rr*math.cos(a))*S,(cy+rr*math.sin(a))*S))
        d.polygon(pts,fill=255)
    star(6.5,9,5.6,0.28)
    star(12.4,4.2,3.0,0.3)
    star(12.6,12.6,2.0,0.3)
    return im
save(cart(), sys.argv[1]+'/gbaCartIcon.png')
save(screens(), sys.argv[1]+'/gbaScreenIcon.png')
save(moon(), sys.argv[1]+'/screenSaverIcon.png')
save(sparkle(), sys.argv[1]+'/introIcon.png')
