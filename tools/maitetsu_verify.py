#!/usr/bin/env python3
"""Structural checks for Maitetsu packs."""
import json, struct
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
F=struct.Struct("<HHHBBBB"); I=struct.Struct("<IIIIHHBBH"); GI=struct.Struct("<HH")

def check(path):
    p=Path(path).read_bytes(); magic,ver,total,sc,_=struct.unpack_from("<8sIIHH",p,0)
    assert magic.startswith(b"MTPK01") and ver==1 and total==len(p)
    secs={}
    for i in range(sc):
        typ,_,off,count,size=struct.unpack_from("<HHIII",p,20+i*16); secs[typ]=(off,count,size)
    meta=struct.unpack_from("<18I",p,secs[0][0])
    nodes,frames,pics,edges,conds,choices,sets,flags,chaps,routes,ends,gg,gi,imgs,codes,chartab,aud,initial=meta
    assert (nodes,frames,pics,chaps,gg,gi,imgs)==(secs[3][1],secs[4][1],secs[5][1],secs[11][1],secs[14][1],secs[15][1],secs[18][1])
    blob=secs[19][2]
    for j in range(imgs):
        off,ln,moff,mlen,w,h,kind,_,_=I.unpack_from(p,secs[18][0]+j*I.size)
        assert off+ln<=blob and (mlen==0 or moff+mlen<=blob)
        assert w>0 and h>0
    for j in range(pics):
        base=secs[5][0]+j*40; bg,cnt,_=struct.unpack_from("<HBB",p,base)
        assert cnt<=3 and bg<=imgs
        for k in range(cnt):
            si,=struct.unpack_from("<H",p,base+4+k*12); assert si<imgs
    for j in range(frames):
        to,tl,pic,sp,dt,fl,_=F.unpack_from(p,secs[4][0]+j*F.size)
        assert pic<pics and sp<=secs[16][1] and tl<codes
    for c in range(chaps):
        tid,node,route,_=struct.unpack_from("<IHBB",p,secs[11][0]+c*8); assert node<nodes
    for j in range(gi):
        ii,lab=GI.unpack_from(p,secs[15][0]+j*GI.size); assert ii<imgs
    return dict(pack=str(path),bytes=len(p),nodes=nodes,frames=frames,pictures=pics,images=imgs,gallery=gi,text_codes=codes,chartab=chartab)

if __name__=="__main__":
    out=[]
    for p in sorted((ROOT/"build"/"maitetsu-packs").glob("*/maitetsu_*.bin")):
        try:
            out.append(dict(check(p), ok=True))
        except Exception as exc:
            out.append(dict(pack=str(p), ok=False, error=repr(exc)))
    dest=ROOT/"build"/"maitetsu-report"/"pack-check.json"
    dest.write_text(json.dumps(out,indent=2,ensure_ascii=False),encoding="utf-8")
    print(json.dumps(out,indent=2,ensure_ascii=False))
