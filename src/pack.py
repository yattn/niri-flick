"""Optional font rebuild. Normal builds use the checked-in glyph masks.
Run FONT=/path/to/NotoSansCJK-Regular.ttc python3 src/pack.py with the JP
face first (2.004), Pillow, NumPy and liblz4.so.1.
"""
import ctypes as ct, os, struct
from pathlib import Path
from PIL import ImageFont
import numpy as np
lz=ct.CDLL("liblz4.so.1")
def pack(data):
    out=ct.create_string_buffer(lz.LZ4_compressBound(len(data)))
    n=lz.LZ4_compress_HC(bytes(data),out,len(data),len(out),9)
    assert n>0
    print(len(data),'->',n,flush=True)
    return struct.pack('<II',len(data),n)+out.raw[:n]

def masks(chars,size):
    # 4-bit alpha atlas from the JP face, generated once at build time.
    f=ImageFont.truetype(os.getenv('FONT','/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc'),size,index=0)
    print(f.getname(),size,len(chars),flush=True)
    data=bytearray(struct.pack('<I',len(chars)))
    for c in sorted(chars):
        bitmap,(ox,oy)=f.getmask2(c,mode='L',anchor='ls')
        w,h=bitmap.size
        pix=np.zeros((size,size),dtype=np.uint8)
        if w*h:
            x=int(round((size-f.getlength(c))/2))+ox
            y=round(size*.875)+oy
            a=np.array(bitmap,dtype=np.uint8).reshape(h,w)
            x0,y0=max(-x,0),max(-y,0)
            x1,y1=min(w,size-x),min(h,size-y)
            if x0<x1 and y0<y1:pix[y+y0:y+y1,x+x0:x+x1]=a[y0:y1,x0:x1]
        pix=((pix.astype(np.uint16)+8)//17).astype(np.uint8).ravel()
        data+=struct.pack('<H',ord(c))+(pix[::2] | (pix[1::2]<<4)).tobytes()
    return data

if __name__=='__main__':
    chars=Path('data/characters.txt').read_text(encoding='utf8').split('\n')[:2]
    Path('data/glyphs.lz4').write_bytes(b''.join(
        pack(masks(row,size)) for row,size in zip(chars,(32,64))))
