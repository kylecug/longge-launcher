import sys
from PIL import Image
out=sys.argv[1]; files=sys.argv[2:]
ims=[Image.open(f) for f in files]
cols=min(4,len(ims)); rows=(len(ims)+cols-1)//cols
S=Image.new('RGB',(cols*262,rows*390),(60,60,60))
for i,im in enumerate(ims):
    S.paste(im,((i%cols)*262+3,(i//cols)*390+3))
S.save(out)
