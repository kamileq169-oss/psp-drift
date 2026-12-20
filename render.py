import struct,sys,math
import numpy as np
from PIL import Image, ImageDraw
def load(fn):
    d=open(fn,'rb').read(); a=np.frombuffer(d,dtype=np.float32).reshape(-1,6).copy(); return a
def render(a,eye,target,out,W=640,H=360,fov=40,bg=(150,180,215)):
    eye=np.array(eye,float);t=np.array(target,float)
    f=t-eye;f/=np.linalg.norm(f);r=np.cross(f,[0,1,0]);r/=np.linalg.norm(r);u=np.cross(r,f)
    tri=a.reshape(-1,3,6)
    P=tri[:,:,:3]-eye
    x=P@r; y=P@u; z=P@f
    ok=(z>0.2).all(axis=1)
    sc=(H/2)/math.tan(math.radians(fov)/2)
    sx=W/2+x/z*sc; sy=H/2-y/z*sc
    depth=z.mean(axis=1)
    order=np.argsort(-depth)
    im=Image.new("RGB",(W,H),bg); d=ImageDraw.Draw(im,"RGBA")
    for i in order:
        if not ok[i]: continue
        c=int(tri[i,0,3].view(np.uint32)); col=(c&255,(c>>8)&255,(c>>16)&255,(c>>24)&255)
        d.polygon([(sx[i,k],sy[i,k]) for k in range(3)],fill=col)
    im.save(out)
if __name__=="__main__":
    a=load(sys.argv[1]); out=sys.argv[2]
    eye=eval(sys.argv[3]); tg=eval(sys.argv[4])
    render(a,eye,tg,out,*(eval(sys.argv[5]) if len(sys.argv)>5 else ()))
