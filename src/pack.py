"""Optional rebuild of data/ and stats.h. Normal builds use the checked-in files.

Copy dictionary00.txt through dictionary09.txt and connection_single_column.txt
from the Mozc revision in NOTICES.txt into ./in/. From the project root, run
FONT=/path/to/NotoSansCJK-Regular.ttc python3 src/pack.py
with the JP face first (2.004), Pillow, NumPy and liblz4.so.1.
"""
import ctypes as ct, hashlib, os, struct
from pathlib import Path
from PIL import ImageFont
import numpy as np
base=Path('in')
# Resulting blob: costs, sorted reading groups, coverage masks for UI and candidates.
lz=ct.CDLL("liblz4.so.1")
def pack(data):
    out=ct.create_string_buffer(lz.LZ4_compressBound(len(data)))
    n=lz.LZ4_compress_HC(bytes(data),out,len(data),len(out),9)
    assert n>0
    print(len(data),'->',n,flush=True)
    return struct.pack('<II',len(data),n)+out.raw[:n]

def write_assets(costs, words, glyphs):
    # The assembler rejoins both halves of the dictionary without padding.
    dest = Path('data')
    dest.mkdir(exist_ok=True)
    mid = len(words) // 2
    (dest/'connection.lz4').write_bytes(costs)
    (dest/'dictionary.lz4.0').write_bytes(words[:mid])
    (dest/'dictionary.lz4.1').write_bytes(words[mid:])
    (dest/'glyphs.lz4').write_bytes(glyphs)
    print('Combined SHA-256:', hashlib.sha256(costs+words+glyphs).hexdigest())

def costs():
    f=base/'connection_single_column.txt'
    if f.exists(): m=np.fromfile(f,dtype=np.int32,sep='\n')
    else: m=np.concatenate([np.fromfile(f,dtype=np.int32,sep='\n') for f in sorted(base.glob("cost*.txt"))])
    assert m[0]==2672 and len(m)==2672**2+1
    print('costs min/max',m.min(),m.max(),flush=True)
    # Saturate out-of-range (ungrammatical) transitions.
    return m[1:].clip(0,32767).astype('<u2').tobytes()
def dictionary():
    groups={}
    for f in sorted(base.glob('dictionary??.txt')):
        for l in f.open(encoding='utf8'):
            k,i,j,c,s,*_ = l.rstrip('\n').split('\t')
            if not (1<=len(k)<=64 and 1<=len(s)<=64):continue
            if any(not ('ぁ'<=x<='ゖ' or x in 'ー・') for x in k) or min(s)<' ' or max(s)>'\ufffd':continue
            i,j,c=int(i),int(j),int(c)
            assert 0<=i<2672 and 0<=j<2672 and 0<=c<32768
            groups.setdefault(k,[]).append((c,i,j,s))
    data=bytearray(struct.pack("<I",len(groups)))
    total=0
    glyphs=set()
    for k in sorted(groups):
        items=sorted(set(groups[k]))
        data+=struct.pack('<HB',len(items),len(k))+bytes(ord(x)-0x3040 for x in k)
        total+=len(items)
        for c,i,j,s in items:
            glyphs.update(s)
            data+=struct.pack('<HHHB',i,j,c,len(s))+s.encode('utf-16-le')
    print('entries',total,'readings',len(groups),'glyphs',len(glyphs),flush=True)
    return data,glyphs,len(groups),total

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

def make():
    costs_data=costs()
    words,chars,n,total=dictionary()
    assert total>800000
    basechars=set(chr(i) for i in range(32,127)) | set(chr(i) for i in range(0x3041,0x3100))
    basechars.update('２、。？！・「」ー〜゛゜→←↑↓‥…小取消確定変換次候補閉入力仮名空白削除英字数字待機保護欄押戻日本語単表示号未選択通信失敗利用不可完了再度左文字上限停止自動手動休止起動編集切替先確認直接反映場所非対応行端末中終了長自動手動付替待機最大間戻方押先短以前動作使時削除安全実機開閉字候補選択英数字')
    write_assets(pack(costs_data),pack(words),
                 pack(masks(chars-basechars,32))+pack(masks(basechars,64)))
    Path("stats.h").write_text(f"#define NREAD {n}\n#define NWORDS {total}\n")
if __name__=='__main__':make()
