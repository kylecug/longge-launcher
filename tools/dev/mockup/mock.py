import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter
OUT = sys.argv[1]; ICONS = sys.argv[2]
ZH = '/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc'
def F(sz): return ImageFont.truetype(ZH, sz, index=1)
f12, f10, f16 = F(12), F(11), F(16)

GAMES = [("马里奥赛车DS","Mario Kart DS","Nintendo","32小时","昨天","48次","2个",True,False),
 ("新超级马里奥兄弟","New Super Mario Bros.","Nintendo","12小时","3天前","15次","1个",False,True),
 ("口袋妖怪 白金","Pokemon Platinum","Nintendo","120小时","12月2日","96次","3个",True,False),
 ("塞尔达传说 幻影沙漏","The Legend of Zelda","Nintendo","18小时","11月20日","20次","1个",False,False),
 ("恶魔城 苍月的十字架","Dawn of Sorrow","Konami","9小时","11月3日","11次","1个",False,True),
 ("雷顿教授与不可思议的小镇","Professor Layton","Level-5","15小时","10月8日","9次","1个",False,False),
 ("勇者斗恶龙9 星空的守护者","Dragon Quest IX","Square Enix","60小时","9月30日","40次","2个",True,False),
 ("动物之森 欢乐假期","Animal Crossing","Nintendo","80小时","9月1日","70次","1个",False,False),
 ("节奏天国 Gold","Rhythm Heaven","Nintendo","5小时","8月12日","6次","1个",False,False),
 ("星之卡比 超级豪华版","Kirby Super Star Ultra","HAL Laboratory","7小时","7月30日","8次","1个",False,False),
]
icons = [Image.open(f'{ICONS}/{i}.bmp').convert('RGB') for i in range(10)]
def dom(im):
    return im.resize((1,1), Image.LANCZOS).getpixel((0,0))
def mix(a,b,t): return tuple(int(a[i]*(1-t)+b[i]*t) for i in range(3))
def ds15(im):  # DS has 15-bit colour
    return im.point(lambda v: v & 0xF8)

STYLES = {
 'A': dict(name='夜幕', bg=(18,20,26), surf=(30,33,42), surf2=(42,46,58), text=(236,238,244), text2=(150,156,172), line=(48,52,64), dark=True, dyn=True),
 'B': dict(name='晨雾', bg=(242,244,247), surf=(255,255,255), surf2=(230,234,240), text=(24,28,36), text2=(110,118,132), line=(222,226,232), dark=False, dyn=True),
 'C': dict(name='掌机', bg=(45,45,48), surf=(62,62,66), surf2=(78,78,84), text=(245,245,245), text2=(170,170,176), line=(70,70,76), dark=True, dyn=False, ring=(0,220,255)),
}
SEL = 0
def accent(S, gi):
    if not S['dyn']: return S.get('ring',(0,200,255))
    c = dom(icons[gi])
    # boost saturation/brightness a bit so it reads as an accent
    mx = max(c); c = tuple(min(255,int(v*230/max(mx,1))) for v in c)
    return c

def glyph(d, k, x, y, c):
    if k=='play': d.polygon([(x+2,y+1),(x+2,y+11),(x+10,y+6)],fill=c)
    elif k=='heart': d.text((x,y-1),'♥',font=f12,fill=c)
    elif k=='check': d.line([(x+1,y+6),(x+4,y+9),(x+10,y+2)],fill=c,width=2)
    elif k=='new': d.arc([x+1,y+1,x+11,y+11],40,330,fill=c,width=2); d.polygon([(x+9,y),(x+12,y+4),(x+8,y+4)],fill=c)
    elif k=='clock': d.ellipse([x+1,y+1,x+11,y+11],outline=c,width=1); d.line([(x+6,y+3),(x+6,y+6),(x+9,y+6)],fill=c)
    elif k=='stats': [d.rectangle([x+1+i*4,y+10-h,x+3+i*4,y+10],fill=c) for i,h in enumerate((4,8,6))]
    elif k=='lang': d.text((x,y-1),'文',font=f12,fill=c)
    elif k=='del': d.line([(x+2,y+2),(x+10,y+10)],fill=c,width=2); d.line([(x+10,y+2),(x+2,y+10)],fill=c,width=2)
    elif k=='back': d.line([(x+7,y+2),(x+3,y+6),(x+7,y+10)],fill=c,width=2)
    elif k=='folder': d.rectangle([x,y+2,x+6,y+4],fill=c); d.rounded_rectangle([x,y+4,x+16,y+13],2,fill=c)

def rr(d, box, r, fill=None, outline=None, width=1):
    d.rounded_rectangle(box, r, fill=fill, outline=outline, width=width)

def txt(d, xy, s, f, fill, maxw=None):
    if maxw:
        while d.textlength(s, font=f) > maxw and len(s) > 1:
            s = s[:-2] + '…'
    d.text(xy, s, font=f, fill=fill)

def statusbar(d, S, fg):
    txt(d,(6,2),'12月15日 周二',f12,fg)
    d.text((196,2),'00:26',font=f12,fill=fg)
    # battery
    d.rectangle([234,4,249,11],outline=fg); d.rectangle([250,6,251,9],fill=fg); d.rectangle([236,6,247,9],fill=fg)

def top_detail(S, gi):
    g = GAMES[gi]; a = accent(S, gi)
    im = Image.new('RGB',(256,192),S['bg']); d = ImageDraw.Draw(im)
    # gradient from game colour
    for y in range(192):
        t = 0.55*(1-y/192) if S['dark'] else 0.35*(1-y/192)
        d.line([(0,y),(255,y)], fill=mix(S['bg'], a if S['dyn'] else S['surf2'], t))
    statusbar(d, S, S['text2'])
    # big icon
    ic = icons[gi].resize((64,64), Image.NEAREST)
    rr(d,[10,24,81,95],8,fill=S['surf'])
    im.paste(ic,(14,28))
    txt(d,(92,26),g[0],f16,S['text'],maxw=158)
    txt(d,(92,46),g[1],f12,S['text2'],maxw=158)
    txt(d,(92,62),g[2],f12,S['text2'],maxw=158)
    # badges
    bx = 92
    if g[7]:
        rr(d,[bx,80,bx+38,94],7,fill=(220,60,90)); d.text((bx+7,81),'收藏',font=f12,fill=(255,255,255)); bx+=44
    if g[8]:
        rr(d,[bx,80,bx+38,94],7,fill=(40,170,90)); d.text((bx+7,81),'通关',font=f12,fill=(255,255,255)); bx+=44
    # stats tiles
    labels = [('游玩时长',g[3]),('上次游玩',g[4]),('启动次数',g[5]),('存档',g[6])]
    for i,(k,v) in enumerate(labels):
        x0 = 10 + i*60; 
        rr(d,[x0,108,x0+55,146],6,fill=S['surf'])
        d.text((x0+5,112),k,font=f10,fill=S['text2'])
        txt(d,(x0+5,127),v,f12,S['text'],maxw=48)
    # file line
    rr(d,[10,154,245,184],6,fill=S['surf'])
    txt(d,(16,157),'SD:/Games/'+g[1].rstrip('.')+'.nds',f10,S['text2'],maxw=226)
    txt(d,(16,170),'64 MB · 中文 · 存档 '+g[6],f10,S['text2'],maxw=226)
    return im

def footer(d, S, items, y=178):
    d.rectangle([0,y-2,255,191], fill=S['surf'])
    x = 6
    for k,label in items:
        d.ellipse([x,y+1,x+11,y+12], fill=S['text2'])
        d.text((x+3,y-1),k,font=f10,fill=S['surf'])
        x += 14
        d.text((x,y),label,font=f12,fill=S['text2']); x += int(d.textlength(label,font=f12)) + 10

def header(d, S, left, right):
    d.rectangle([0,0,255,15], fill=S['surf'])
    glyph(d,'back',4,2,S['text2'])
    txt(d,(18,1),left,f12,S['text'],maxw=170)
    w = d.textlength(right,font=f12); d.text((250-w,1),right,font=f12,fill=S['text2'])

def bottom_list(S, sel=SEL, first=0, menu=False):
    im = Image.new('RGB',(256,192),S['bg']); d = ImageDraw.Draw(im)
    a = accent(S, sel)
    header(d,S,'SD:/Games','10 个游戏')
    RH = 32; y0 = 18
    for r in range(5):
        gi = first + r; y = y0 + r*RH
        g = GAMES[gi]
        if gi == sel:
            if S.get('ring'):
                rr(d,[3,y,252,y+RH-2],6,fill=S['surf2'],outline=S['ring'],width=2)
            else:
                rr(d,[3,y,252,y+RH-2],6,fill=mix(S['bg'],a,0.30 if S['dark'] else 0.18))
                d.rectangle([3,y+6,5,y+RH-8],fill=a)
        elif not S['dark']:
            pass
        ic = icons[gi]
        im.paste(ic.resize((28,28),Image.LANCZOS),(10,y+1))
        txt(d,(44,y+1),g[0],f12,S['text'],maxw=180)
        txt(d,(44,y+15),g[1],f10,S['text2'],maxw=180)
        if g[7]: d.text((238,y+8),'♥',font=f12,fill=(230,70,100))
        elif g[8]: glyph(d,'check',237,y+9,(50,190,100))
        if gi != sel and r < 4: d.line([(44,y+RH-1),(250,y+RH-1)],fill=S['line'])
    # scrollbar
    d.rectangle([253,20,254,174],fill=S['line']); d.rectangle([253,20,254,90],fill=S['text2'])
    footer(d,S,[('A','打开'),('X','收藏'),('Y','菜单'),('L','首字母')])
    if menu:
        sc = Image.new('RGB',(256,192),(0,0,0)); im = Image.blend(im, sc, 0.5); d = ImageDraw.Draw(im)
        rr(d,[0,64,255,200],10,fill=S['surf'])
        d.rectangle([118,68,137,70],fill=S['text2'])
        d.text((10,76),'马里奥赛车DS',font=f12,fill=S['text']); d.text((200,76),'关于',font=f12,fill=S['text2'])
        items = [('play','开始游戏'),('heart','取消收藏'),('check','标记通关'),('new','新存档'),('clock','最近游玩'),('stats','统计'),('lang','语言：中文'),('del','删除游戏')]
        for i,(ic_,lab) in enumerate(items):
            cx = 6 + (i%2)*125; cy = 96 + (i//2)*22
            if i == 0: rr(d,[cx,cy-2,cx+120,cy+16],6,fill=mix(S['surf'],a,0.35))
            col = (230,80,90) if lab=='删除游戏' else S['text']
            glyph(d,ic_,cx+6,cy+1,(230,80,90) if ic_=='del' else (S['text'] if i==0 else a)); d.text((cx+24,cy),lab,font=f12,fill=col)
    return im

def bottom_grid(S, sel=SEL):
    im = Image.new('RGB',(256,192),S['bg']); d = ImageDraw.Draw(im)
    a = accent(S, sel)
    header(d,S,'SD:/Games','10 个游戏')
    for i in range(10):
        c, r = i%5, i//5
        cx = 10 + c*48 + 4; cy = 26 + r*56
        if i == sel:
            col = S.get('ring', a)
            rr(d,[cx-8,cy-8,cx+39,cy+39],9,fill=S['surf2'],outline=col,width=2)
            im.paste(icons[i].resize((40,40),Image.NEAREST),(cx-4,cy-4))
        else:
            rr(d,[cx-3,cy-3,cx+34,cy+34],7,fill=S['surf'])
            im.paste(icons[i],(cx,cy))
            if GAMES[i][7]: d.text((cx+26,cy+24),'♥',font=f10,fill=(230,70,100))
    # name bar
    rr(d,[6,140,249,172],8,fill=S['surf'])
    txt(d,(14,142),GAMES[sel][0],f12,S['text'],maxw=228)
    txt(d,(14,157),GAMES[sel][1]+' · '+GAMES[sel][2],f10,S['text2'],maxw=228)
    footer(d,S,[('A','打开'),('X','收藏'),('Y','菜单'),('R','切换视图')])
    return im

def bottom_home(S):
    im = Image.new('RGB',(256,192),S['bg']); d = ImageDraw.Draw(im)
    a = accent(S, 2)
    header(d,S,'SD:/','主页')
    d.text((8,19),'最近游玩',font=f12,fill=S['text2'])
    for i,gi in enumerate([2,0,6,1,7]):
        x = 8 + i*49; y = 36
        if i == 0:
            rr(d,[x-3,y-3,x+46,y+46],9,fill=S['surf2'],outline=S.get('ring',a),width=2)
            im.paste(icons[gi].resize((40,40),Image.NEAREST),(x+1,y+1))
        else:
            rr(d,[x,y,x+43,y+43],8,fill=S['surf'])
            im.paste(icons[gi],(x+6,y+6))
    d.text((8,86),'文件夹',font=f12,fill=S['text2'])
    for i,(n,cnt) in enumerate([('Games','10 个游戏'),('GBA','4 个游戏'),('Homebrew','6 个程序')]):
        y = 102 + i*24
        rr(d,[6,y,249,y+21],6,fill=S['surf'])
        glyph(d,'folder',12,y+4,mix(S['surf'],a,0.7))
        d.text((36,y+4),n,font=f12,fill=S['text']); w=d.textlength(cnt,font=f10); d.text((240-w,y+5),cnt,font=f10,fill=S['text2'])
    footer(d,S,[('A','打开'),('Y','菜单'),('ST','设置')])
    return im

def stack(top, bot):
    im = Image.new('RGB',(256,392),(0,0,0)); im.paste(ds15(top),(0,0)); im.paste(ds15(bot),(0,200)); return im

for k,S in STYLES.items():
    shots = [('列表', stack(top_detail(S,SEL), bottom_list(S))),
             ('图标格', stack(top_detail(S,SEL), bottom_grid(S))),
             ('菜单', stack(top_detail(S,SEL), bottom_list(S,menu=True))),
             ('主页', stack(top_detail(S,2), bottom_home(S)))]
    W = len(shots)*(256+12)+12
    sheet = Image.new('RGB',(W,392+40),(28,28,30)); sd = ImageDraw.Draw(sheet)
    sd.text((12,6),f'方案{k}「{S["name"]}」',font=f16,fill=(255,255,255))
    for i,(lab,im) in enumerate(shots):
        sheet.paste(im,(12+i*268,32)); im.save(f'{OUT}/{k}_{lab}.png')
        sd.text((12+i*268+100,6+4),lab,font=f12,fill=(180,180,180))
    sheet = sheet.resize((sheet.width*2, sheet.height*2), Image.NEAREST)
    sheet.save(f'{OUT}/方案{k}-{S["name"]}.png')
print('ok')
