#!/usr/bin/env python3
"""TOTONO (君と彼女と彼女の恋。) TTPK01 single-pack builder for FoloToy AI Passport.
B192 single pack + full 632-node text + 1B chapter entries.
"""
from __future__ import annotations
import argparse, hashlib, io, json, math, re, struct, subprocess, sys
from collections import Counter, OrderedDict
from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SRC = ROOT / "build/upstream-totono/src/common"
DEFAULT_STAGE1 = ROOT / "tools/data"

MAGIC = b"TTPK01\0\0"
VERSION = 1
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")
SEC_NAMES = ["META","CHARTAB","TEXT","NODE","FRAME","PICTURE","SPRITE","EDGE","COND","CHOICE","SET","FLAG","CHAPTER","ROUTE","ENDING","GALLERY_TAB","GALLERY_GROUP","GALLERY_ITEM","MEMORY","SPEAKER","IMAGE","BLOB","AUDIO","UI","OP","OPCUE","NODE_LABEL"]
SEC={n:i for i,n in enumerate(SEC_NAMES)}; SEC_COUNT=len(SEC_NAMES)
META_FMT=struct.Struct("<22I4H")
NODE_FMT=struct.Struct("<IIHI"+"H"*11+"BB")
FRAME_FMT=struct.Struct("<IHHHBB")
SPRITE_FMT=struct.Struct("<HHhhhhHHBBH")
PICTURE_FMT=struct.Struct("<HBB5H")
EDGE_FMT=struct.Struct("<HBBHH"+"HBBhH"*2)
EXPR_FMT=struct.Struct("<BBh")  # op, pad, arg
CHOICE_FMT=struct.Struct("<IHHBBHBBhH"+"HBBhH")  # 26 bytes
SET_FMT=struct.Struct("<HBBI")
FLAG_FMT=struct.Struct("<IBBH")
CHAPTER_FMT=struct.Struct("<IHHBB")
ROUTE_FMT=struct.Struct("<IHHHH")
ENDING_FMT=struct.Struct("<IIHHI")
GALLERY_TAB_FMT=struct.Struct("<IHH")
GALLERY_GROUP_FMT=struct.Struct("<IHHBB")
GALLERY_ITEM_FMT=struct.Struct("<HI")
MEMORY_FMT=struct.Struct("<IIIHBB")
IMAGE_FMT=struct.Struct("<IIIIHHBBH")
AUDIO_FMT=struct.Struct("<IIHBB")
UI_FMT=struct.Struct("<8H")
OP_FMT=struct.Struct("<IHHI")
OPCUE_FMT=struct.Struct("<IHH")
NODE_LABEL_FMT=struct.Struct("<I")

ART_W, ART_H = 192, 108
REF_W, REF_H = 432.0, 243.0
SCALE = ART_W / REF_W
SCENE_Q, SPRITE_Q, TITLE_Q, OP_Q = 36, 60, 45, 38
ALPHA_BITS = 4
AUDIO_RATE = 8000
TARGET_END=0xFFFF; TARGET_MISSING=0xFFFE
IMG_SCENE=0; IMG_BODY=1; IMG_FACE=2; IMG_TITLE=3; IMG_OP=4
SET_SET=0; SET_ADD=1; SET_COPY=2
EXPR_PUSH_VAR=0; EXPR_PUSH_NUM=1; EXPR_EQ=2; EXPR_NE=3; EXPR_GE=4; EXPR_GT=5; EXPR_LE=6; EXPR_LT=7; EXPR_AND=8; EXPR_OR=9; EXPR_NOT=10

def jpeg_bytes(im,q,sub=2):
    b=io.BytesIO(); im.save(b,'JPEG',quality=q,optimize=True,progressive=False,subsampling=sub); return b.getvalue()
def varint(n):
    o=bytearray()
    while True:
        b=n&0x7f;n>>=7
        if n:o.append(b|0x80)
        else:o.append(b);return bytes(o)
def rle_alpha(alpha,bits):
    w,h=alpha.size;maxv=(1<<bits)-1;raw=bytes((v*maxv+127)//255 for v in alpha.tobytes());out=bytearray()
    for y in range(h):
        row=raw[y*w:(y+1)*w];vals=[];lens=[];prev=row[0];run=1
        for v in row[1:]:
            if v==prev:run+=1
            else:vals.append(prev);lens.append(run);prev=v;run=1
        vals.append(prev);lens.append(run);out+=varint(len(vals))
        for l in lens:out+=varint(l)
        acc=0;nb=0
        for v in vals:
            acc=(acc<<bits)|v;nb+=bits
            while nb>=8:
                nb-=8;out.append((acc>>nb)&0xff);acc&=(1<<nb)-1 if nb else 0
        if nb:out.append((acc<<(8-nb))&0xff)
    return bytes(out)
def bleed_mask_rgb(im,threshold=128,rounds=2):
    arr=np.asarray(im,dtype=np.uint8);rgb=arr[:,:,:3].copy();valid=arr[:,:,3]>=threshold
    out=np.zeros_like(rgb);out[valid]=rgb[valid];h,w=valid.shape
    for _ in range(rounds):
        new_rgb=out.copy();new_valid=valid.copy()
        for dy,dx in ((-1,0),(1,0),(0,-1),(0,1),(-1,-1),(-1,1),(1,-1),(1,1)):
            ys0=max(0,-dy);ys1=min(h,h-dy);xs0=max(0,-dx);xs1=min(w,w-dx)
            sv=valid[ys0:ys1,xs0:xs1];sr=out[ys0:ys1,xs0:xs1]
            dv=new_valid[ys0+dy:ys1+dy,xs0+dx:xs1+dx];dr=new_rgb[ys0+dy:ys1+dy,xs0+dx:xs1+dx]
            fill=(~dv)&sv;dr[fill]=sr[fill];dv[fill]=True
        out=new_rgb;valid=new_valid
    out[~valid]=0
    return Image.fromarray(out,'RGB')
def adpcm_encode(samples):
    step_table=[7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
    index_table=[-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8]
    block=2048; out=bytearray()
    for start in range(0,len(samples),block):
        chunk=samples[start:start+block]
        if not chunk: break
        if len(chunk)<block: chunk=list(chunk)+[chunk[-1]]*(block-len(chunk))
        predictor=int(chunk[0]); index=0; out+=struct.pack('<hBB',predictor,index,0); nibbles=bytearray()
        for sample in chunk:
            step=step_table[index]; diff=int(sample)-predictor; sign=0
            if diff<0: sign=8; diff=-diff
            delta=min(7,diff*4//step) if step else 0
            predictor += (step*(2*delta+1)//8)*(-1 if sign else 1)
            predictor=max(-32768,min(32767,predictor)); index=max(0,min(88,index+index_table[delta])); nibbles.append((sign|delta)&0x0F)
        for i in range(0,len(nibbles)-1,2): out.append((nibbles[i]<<4)|nibbles[i+1])
        if len(nibbles)&1: out.append(nibbles[-1]<<4)
    return bytes(out)
def encode_audio(src_common:Path, rate:int):
    import imageio_ffmpeg
    ff=imageio_ffmpeg.get_ffmpeg_exe(); tracks=[]
    for kind,name in ((0,'title-bgm.opus'),(1,'opening-bgm.opus')):
        pcm=subprocess.run([ff,'-v','error','-i',str(src_common/name),'-f','s16le','-ac','1','-ar',str(rate),'-'],capture_output=True,check=True).stdout
        samples=struct.unpack('<'+'h'*(len(pcm)//2),pcm)
        enc=adpcm_encode(samples)
        tracks.append(dict(kind=kind,name=name,samples=len(samples),rate=rate,seconds=round(len(samples)/rate,3),adpcm=enc))
    return tracks

# RPN compiler for graph.js conditions
class CondParser:
    def __init__(self,tokens):
        self.t=tokens; self.i=0
    def peek(self): return self.t[self.i] if self.i<len(self.t) else None
    def take(self): v=self.t[self.i]; self.i+=1; return v
    def parse_or(self):
        left=self.parse_and(); out=[left]
        while self.peek() and self.peek()=='||': self.take(); out.append(self.parse_and())
        if len(out)==1: return left
        # left-assoc: (((a OR b) OR c)) encoded postfix
        toks=list(out[0])
        for right in out[1:]: toks += list(right)+[('OP','OR')]
        return toks
    def parse_and(self):
        left=self.parse_not(); out=[left]
        while self.peek() and self.peek()=='&&': self.take(); out.append(self.parse_not())
        if len(out)==1: return left
        toks=list(out[0])
        for right in out[1:]: toks += list(right)+[('OP','AND')]
        return toks
    def parse_not(self):
        if self.peek()=='!': self.take(); return list(self.parse_not())+[('OP','NOT')]
        return self.parse_primary()
    def parse_value(self):
        t=self.take(); return t
    def parse_primary(self):
        if self.peek()=='(':
            self.take(); v=self.parse_or(); assert self.take()==')'; return v
        lhs=self.parse_value(); op=self.peek()
        if op in ('==','!=','>=','<=','>','<'):
            self.take(); rhs=self.parse_value(); return [lhs,rhs,('OP',op)]
        return [lhs]
    def parse(self):
        v=self.parse_or(); assert self.i==len(self.t),('trailing',self.t[self.i:]); return v
TOKEN_RE=re.compile(r'\s*(\|\||&&|==|!=|>=|<=|[!()<>]|[A-Za-z_][A-Za-z0-9_]*|\d+)')
def tokenize_expr(s):
    s=(s or '').strip()
    if not s: return []
    out=[]; pos=0
    while pos<len(s):
        m=TOKEN_RE.match(s,pos)
        if not m: raise SystemExit(f'bad expr {s!r} at {pos}')
        tok=m.group(1); out.append(tok); pos=m.end()
        while pos<len(s) and s[pos].isspace(): pos+=1
    return out
def compile_expr(expr,flag_index):
    # returns list of (op,arg) tokens
    if not expr: return []
    toks=tokenize_expr(expr)
    # convert bare identifiers/numbers; note tokenizer may produce '(' etc
    toks2=[]
    for tok in toks:
        if tok in ('&&','||','==','!=','>=','<=','>','<','!','(',')'): toks2.append(tok)
        elif re.match(r'^\d+$',tok): toks2.append(('NUM',int(tok)))
        elif tok in ('true','false'): toks2.append(('NUM',1 if tok=='true' else 0))
        else: toks2.append(('VAR',flag_index[tok]))
    p=CondParser(toks2); rpn=p.parse(); out=[]
    for item in rpn:
        if isinstance(item,tuple):
            kind,val=item
            if kind=='VAR': out.append((EXPR_PUSH_VAR,val))
            elif kind=='NUM': out.append((EXPR_PUSH_NUM,val))
            else:
                op={'==':EXPR_EQ,'!=':EXPR_NE,'>=':EXPR_GE,'>':EXPR_GT,'<=':EXPR_LE,'<':EXPR_LT,'AND':EXPR_AND,'OR':EXPR_OR,'NOT':EXPR_NOT}[val]; out.append((op,0))
    return out
def parse_set_pair(pair):
    k,v=pair
    if isinstance(v,str) and v.startswith('+'):
        return k,SET_ADD,int(v[1:] or 0)
    if isinstance(v,str) and v.startswith('@'):
        return k,SET_COPY,v[1:]
    return k,SET_SET,int(v)

EMPTY=0xFFFF

def encode_scope(src:Path, out_path:Path, manifest_path:Path | None, stage1:Path):
    graph=json.loads((src/'graph.js').read_text(encoding='utf-8').split('=',1)[1].strip().rstrip(';'))
    gallery=json.loads((src/'gallery.txt').read_text(encoding='utf-8'))
    reach_file = stage1 / 'reachability.json'
    if not reach_file.is_file(): raise SystemExit(f'missing reachability data: {reach_file}')
    reach=json.loads(reach_file.read_text(encoding='utf-8'))
    unreach=set(reach['strictNewGame']['unreachableNodeList'])
    nodes=graph['nodes']; node_ids=sorted(nodes.keys())
    # flags
    flag_names=[]; flag_seen={}
    globals_set=set(graph.get('globalFlags',[]))|{'complete'}
    def need_flag(name, force_global=False):
        if name not in flag_seen:
            flag_seen[name]=len(flag_names); flag_names.append(name)
        return flag_seen[name]
    for g in graph.get('globalFlags',[]): need_flag(g)
    cond_re=re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
    for n in nodes.values():
        for e in [*(n.get('next') or []),*(n.get('choices') or [])]:
            if e.get('when'):
                for m in cond_re.findall(e['when']):
                    if m not in ('true','false'): need_flag(m, m in globals_set)
        for p in n.get('sets') or []: need_flag(p[0], p[0] in globals_set)
        for k in n.get('complete') or []: need_flag(k, True)
        for c in n.get('choices') or []:
            for p in [*(c.get('effect') and [c['effect']] or []),*(c.get('effects') or [])]: need_flag(p[0], p[0] in globals_set)
    # ensure global flags kept even if only in globalFlags
    for name in graph.get('globalFlags',[]): need_flag(name, True)
    assert len(flag_names)<=80, len(flag_names)
    # collect strings & chartab
    strings=[]; string_set=set()
    def add_str(s):
        if s not in string_set: string_set.add(s); strings.append(s)
    speakers=['']; speaker_ids={'':0}
    frame_texts=[]; all_chars=set()
    for nid in node_ids:
        add_str(nid)
        n=nodes[nid]
        for c in n.get('choices') or []: add_str(c.get('text',''))
        for ch in n.get('chunks') or []:
            arr=json.loads((src/'story'/ch['file']).read_text(encoding='utf-8'))
            for fr in arr:
                t=fr.get('t','') or ''
                frame_texts.append(t); all_chars.update(t)
                s=fr.get('s','') or ''
                if s not in speaker_ids: speaker_ids[s]=len(speakers); speakers.append(s)
                all_chars.update(s)
        label=n.get('chapter') or nid; add_str(label)
    for c in graph.get('chapters',[]): add_str(c.get('title','')); add_str(c.get('route',''))
    for e in graph.get('endings',[]): add_str(e.get('title','')); add_str(e.get('id',''))
    for tab in gallery['tabs']:
        add_str(tab.get('label',''))
        for grp in tab['groups']:
            add_str(grp.get('title','')); add_str(grp.get('label',''))
            for i in range(len(grp.get('variants',[]))): add_str(f'差分 {i+1}')
    # UI strings
    for s in ['新的故事','继续游戏','章节选择','CG 与特典','设置','关于','主线章节','电台干扰','未采用章回','特典','OP 鉴赏','自动阅读','快进','试读结束','保存进度','读取进度','游戏菜单','CG 鉴赏','返回标题']:
        add_str(s); all_chars.update(s)
    # ensure id strings and all story chars in chartab; add any ASCII needed
    for s in strings: all_chars.update(s)
    all_chars.update(chr(c) for c in range(0x20,0x7f))
    chartab=sorted(all_chars, key=ord)
    if len(chartab)>4095: raise SystemExit(f'chartab too big {len(chartab)}')
    code_of={ch:i+1 for i,ch in enumerate(chartab)}
    codes=[0]; string_offsets={}
    def append_string(s):
        s=s or ''
        if s in string_offsets: return string_offsets[s]
        off=len(codes); codes.extend(code_of[c] for c in s); codes.append(0); string_offsets[s]=off; return off
    for s in strings: append_string(s)
    # speakers after strings
    speaker_offsets=[append_string(s) for s in speakers]
    # flags after
    flag_records=[]
    for name in flag_names:
        idx=flag_seen[name]; name_off=append_string(name)
        flag_records.append(FLAG_FMT.pack(name_off, 0, 1 if name in globals_set else 0, 0))
    # image map & encoding (scenes/sprites/titles/logo/OP)
    blob=bytearray(); image_records=[]; img_index=OrderedDict()
    image_bytes_by_kind=Counter(); image_count_by_kind=Counter()
    def add_image(rel, kind, data, mask=b'', w=0,h=0,flags=0):
        off=len(blob); blob.extend(data); mask_off=len(blob) if mask else 0; blob.extend(mask)
        idx=len(image_records); img_index[rel]=idx
        image_records.append(dict(off=off,len=len(data),mask_off=mask_off,mask_len=len(mask),w=w,h=h,kind=kind,flags=flags,rel=rel))
        image_bytes_by_kind[kind]+=len(data)+len(mask); image_count_by_kind[kind]+=1
        return idx
    # all 979 images: scenes + sprites
    all_scene_files=[]
    for sub in ['bg','ev','ef','mv']:
        for p in sorted((src/'images'/sub).glob('*')): all_scene_files.append((f'/common/images/{sub}/{p.name}',p))
    for rel,p in all_scene_files:
        with Image.open(p) as im:
            im2=im.convert('RGB').resize((ART_W,ART_H),Image.Resampling.LANCZOS)
            data=jpeg_bytes(im2,SCENE_Q,2)
        add_image(rel,IMG_SCENE,data,w=ART_W,h=ART_H)
    sprite_paths=sorted((src/'images/sp').glob('*'))
    for p in sprite_paths:
        rel=f'/common/images/sp/{p.name}'
        with Image.open(p) as im:
            rgba=im.convert('RGBA')
            tw=max(1,round(rgba.width*SCALE)); th=max(1,round(rgba.height*SCALE))
            rgba=rgba.resize((tw,th),Image.Resampling.LANCZOS)
            alpha=rgba.getchannel('A')
            rgb=bleed_mask_rgb(rgba,128,2)
            data=jpeg_bytes(rgb,SPRITE_Q,0)
            mask=rle_alpha(alpha,ALPHA_BITS) if alpha.getextrema()!=(255,255) else b''
        flags=(1 | (ALPHA_BITS<<1)) if mask else 0
        add_image(rel,IMG_FACE,data,mask,w=tw,h=th,flags=flags)
    # titles 4 + logo as B192 images
    title_rels=[]
    for i in range(4):
        p=src/'ui'/f'title{i}.jpg'; rel=f'/common/ui/title{i}.jpg'
        with Image.open(p) as im:
            im2=im.convert('RGB').resize((ART_W,ART_H),Image.Resampling.LANCZOS)
            data=jpeg_bytes(im2,TITLE_Q,2)
        title_rels.append(add_image(rel,IMG_TITLE,data,w=ART_W,h=ART_H))
    p=src/'logo.png'; rel='/common/logo.png'
    with Image.open(p) as im:
        im2=im.convert('RGB').resize((ART_W,ART_H),Image.Resampling.LANCZOS)
        data=jpeg_bytes(im2,TITLE_Q,2)
    logo_img=add_image(rel,IMG_TITLE,data,w=ART_W,h=ART_H)
    # OP frames: 393 keyframes, 5fps, q38; use cues from opening.js
    op_js=(src/'opening.js').read_text(encoding='utf-8')
    cues=json.loads(re.search(r'export const OPENING_CUES = (\[\[.*?\]\]);',op_js,re.S).group(1))
    op_files=sorted((src/'opening').rglob('*.jpg'))
    op_first_idx=None; op_counts=0; op_rows=[]
    # opening frames keyed by kf index; cues already [atMs,kf]
    for kf in range(len(op_files)):
        p=src/'opening'/f'{kf//48:02d}'/f'{kf%48:02d}.jpg'
        with Image.open(p) as im:
            im2=im.convert('RGB').resize((ART_W,ART_H),Image.Resampling.LANCZOS)
            data=jpeg_bytes(im2,OP_Q,2)
        idx=add_image(f'/common/opening/{kf}',IMG_OP,data,w=ART_W,h=ART_H)
        if op_first_idx is None: op_first_idx=idx
        op_counts+=1
    # frame/picture/sprite generation + node records etc; need text codes per node after prep strings
    sprite_index=OrderedDict(); sprite_records=[]
    picture_index=OrderedDict(); picture_records=[]
    frame_records=[]; node_rows=[]; node_label_rows=[]
    edge_rows=[]; expr_rows=[]; choice_rows=[]; set_rows=[]
    # precompute picture per frame using incremental state from raw frames (b/p carry)
    def get_sprite_ref(it):
        item=it
        if isinstance(item,dict):
            srcp=item.get('src'); bw=item.get('width'); bh=item.get('height'); bx=item.get('left',0); by=item.get('top',0); slot=item.get('slot','C'); opacity=item.get('opacity',1)
        else:
            srcp,bw,bh,bx,by,slot,opacity=item[:7]
        bimg=img_index[srcp]; bx2=round(bx*SCALE); by2=round(by*SCALE)
        key=(bimg,bx2,by2,int(255 if opacity else 0))
        if key not in sprite_index:
            sprite_index[key]=len(sprite_records)
            sprite_records.append(SPRITE_FMT.pack(bimg,EMPTY,bx2,by2,0,0,0,0,255 if opacity else 0,0,0))
        return sprite_index[key]
    def get_picture(bg_rel, sprites):
        bg=img_index.get(bg_rel,EMPTY) if bg_rel else EMPTY
        key=(bg,tuple(sprites))
        if key not in picture_index:
            picture_index[key]=len(picture_records)
            ids=list(sprites)[:5]+[EMPTY]*max(0,5-len(sprites))
            picture_records.append(PICTURE_FMT.pack(bg,len(sprites),0,*ids[:5]))
        return picture_index[key]
    # endings map
    ending_map={e['id']:i for i,e in enumerate(graph['endings'])}
    node_ending={}
    for nid,n in nodes.items():
        for e in n.get('next') or []:
            if e.get('to')=='@end' and e.get('ending') in ending_map:
                node_ending[nid]=ending_map[e['ending']]
    # chapters / routes
    main_ch=graph.get('chapters',[])
    main_ids=[c['id'] for c in main_ch if c['id']!='z9000']
    radio_ids=['z9000','z9001','z9011','z9021','z9031','z9041','z9051','z9061','z9071','z9081','z9091']
    rest_ids=sorted([n for n in unreach if n not in set(radio_ids)])
    chapter_rows=[]; chapter_titles=[]; chapter_nodes={}
    route_defs=[('主线章节',main_ids),('电台干扰',radio_ids),('未采用章回 · 特典',rest_ids)]
    route_rows=[]; node_chapter={}
    for ridx,(rtitle,ids) in enumerate(route_defs):
        first=len(chapter_rows); entry=EMPTY
        for cid in ids:
            if cid not in nodes: continue
            if cid in [c['id'] for c in main_ch] and ridx==0:
                title=next(c['title'] for c in main_ch if c['id']==cid)
            else:
                if cid.startswith('z2'): title=f'日期特典 · {cid}'
                elif cid.startswith('z91'): title=f'电台特典 · {cid}'
                elif cid=='z9200': title=f'存档锁定 · {cid}'
                elif cid.startswith('e22') or cid.startswith('e21'): title=f'日程未采用 · {cid}'
                elif cid.startswith('e115') or cid.startswith('e114'): title=f'e1151 连锁 · {cid}'
                elif cid=='e2209a': title=f'e2209 支线 · {cid}'
                elif cid in ('e3311',): title=f'未采用支线 · {cid}'
                elif cid in ('e1167b','e1167d'): title=f'作弊码副本 · {cid}'
                elif cid in ('e3522a','e3522b'): title=f'终幕后日谈 · {cid}'
                elif cid.startswith('z9'): title=f'电台 · {cid}'
                else: title=f'未采用章回 · {cid}'
            if cid.startswith('z900') or cid.startswith('z901') or cid.startswith('z902') or cid.startswith('z903') or cid.startswith('z904') or cid.startswith('z905') or cid.startswith('z906') or cid.startswith('z907') or cid.startswith('z908') or cid.startswith('z909'):
                if ridx==1: title=f'电台干扰 · {cid}'
            toff=append_string(title)
            node_idx=node_ids.index(cid); chidx=len(chapter_rows)
            node_chapter[cid]=chidx; entry=node_idx if entry==EMPTY else entry
            chapter_rows.append(CHAPTER_FMT.pack(toff,node_idx,ridx,1,0))
        route_rows.append(ROUTE_FMT.pack(append_string(rtitle),first,len(chapter_rows)-first,entry,1))
    # ending rows
    ending_rows=[]
    for eid,title,kind,node_id in [(e['id'],e['title'],e['kind'],e['node']) for e in graph['endings']]:
        body=f'{title} · {kind}'
        ending_rows.append(ENDING_FMT.pack(append_string(title),append_string(body),node_ids.index(node_id),0,0))
    # node records & frame texts
    # build node index map
    node_index={nid:i for i,nid in enumerate(node_ids)}
    for nid in node_ids:
        n=nodes[nid]
        # sets/completes
        set_first=len(set_rows)
        for p in n.get('sets') or []:
            key,op,val=parse_set_pair(p); arg=flag_seen[val] if op==SET_COPY else val
            set_rows.append(SET_FMT.pack(flag_seen[key],op,0,arg&0xFFFFFFFF))
        set_count=len(set_rows)-set_first
        comp_first=len(set_rows)
        for comp in n.get('complete') or []:
            set_rows.append(SET_FMT.pack(flag_seen[comp],SET_SET,0,1))
        comp_count=len(set_rows)-comp_first
        # edges
        edge_first=len(edge_rows)
        for x in n.get('next') or []:
            to=x.get('to'); to_idx=node_index.get(to,TARGET_END if to=='@end' else TARGET_MISSING)
            toks=compile_expr(x.get('when'),flag_seen); ef=len(expr_rows); expr_rows.extend(EXPR_FMT.pack(op,0,arg) for op,arg in toks)
            esets=[]
            for pair in (x.get('sets') or [])[:2]:
                key,op,val=parse_set_pair(pair); arg=flag_seen[val] if op==SET_COPY else val
                esets.append((flag_seen[key],op,arg))
            while len(esets)<2: esets.append((EMPTY,0,0))
            edge_rows.append(EDGE_FMT.pack(to_idx & 0xFFFF,0,min(255,len(toks)),ef,0,esets[0][0],esets[0][1],0,esets[0][2],0,esets[1][0],esets[1][1],0,esets[1][2],0))
        edge_count=len(edge_rows)-edge_first
        # choices
        choice_first=len(choice_rows)
        for c in n.get('choices') or []:
            toff=append_string(c.get('text','')); to=c.get('to'); to_idx=node_index.get(to,TARGET_END if to=='@end' else TARGET_MISSING)
            toks=compile_expr(c.get('when'),flag_seen); ef=len(expr_rows); expr_rows.extend(EXPR_FMT.pack(op,0,arg) for op,arg in toks)
            effs=[]
            if c.get('effect'): effs.append(c['effect'])
            if c.get('effects'): effs.extend(c['effects'])
            effs=effs[:2]
            ev=[]; eo=[]; ec=[]
            for p in effs:
                key,op,val=parse_set_pair(p); arg=flag_seen[val] if op==SET_COPY else val
                ev.append(flag_seen[key]); eo.append(op); ec.append(arg)
            while len(ev)<2: ev.append(EMPTY); eo.append(0); ec.append(0)
            choice_rows.append(CHOICE_FMT.pack(toff,to_idx & 0xFFFF,ef,min(255,len(toks)),0,ev[0],eo[0],0,ec[0],0,ev[1],eo[1],0,ec[1],0))
        choice_count=len(choice_rows)-choice_first
        # frames + text
        text_base=len(codes); frame_first=len(frame_records)
        op_positions=set(int(x) for x in (n.get('ops') or []))
        cur_bg=EMPTY; cur_sprites=[]
        local_idx=0
        for ch in n.get('chunks') or []:
            arr=json.loads((src/'story'/ch['file']).read_text(encoding='utf-8'))
            for fr in arr:
                if 'b' in fr:
                    b=fr.get('b') or ''
                    cur_bg=img_index.get(b,EMPTY) if b else EMPTY
                    if b and cur_bg==EMPTY: raise SystemExit('missing bg '+b)
                if 'p' in fr:
                    cur_sprites=[get_sprite_ref(it) for it in (fr.get('p') or [])]
                pic=get_picture(None,cur_sprites) if False else None
                # get_picture uses path->index; we already store bg image index; use direct picture cache
                key=(cur_bg,tuple(cur_sprites))
                if key not in picture_index:
                    picture_index[key]=len(picture_records)
                    ids=list(cur_sprites)[:5]+[EMPTY]*max(0,5-len(cur_sprites))
                    picture_records.append(PICTURE_FMT.pack(cur_bg,len(cur_sprites),0,*ids[:5]))
                pic=picture_index[key]
                text=fr.get('t','') or ''
                off=len(codes)-text_base
                codes.extend(code_of[c] for c in text); codes.append(0)
                sp=fr.get('s','') or ''; spk=speaker_ids.get(sp,0)
                frame_records.append(FRAME_FMT.pack(off,len(text),pic,spk,1 if local_idx in op_positions else 0,0))
                local_idx+=1
        frame_count=len(frame_records)-frame_first
        node_rows.append(NODE_FMT.pack(string_offsets[nid],frame_first,frame_count,text_base,edge_first,edge_count,choice_first,choice_count,set_first,set_count,comp_first,comp_count,node_chapter.get(nid,EMPTY),0,node_ending.get(nid,EMPTY),0,0))
        node_label_rows.append(NODE_LABEL_FMT.pack(string_offsets.get(n.get('chapter') or nid,0)))
    # fix node row chapter field? above uses node_chapter before chapters built? chapters built before nodes yes.
    # gallery tabs/groups/items
    gtab_rows=[]; ggroup_rows=[]; gitem_rows=[]
    for ti,tab in enumerate(gallery['tabs']):
        fg=len(ggroup_rows)
        for grp in tab['groups']:
            fi=len(gitem_rows)
            for i,v in enumerate(grp.get('variants',[])):
                img=img_index.get(v,EMPTY)
                gitem_rows.append(GALLERY_ITEM_FMT.pack(img,append_string(f'差分 {i+1}')))
            ggroup_rows.append(GALLERY_GROUP_FMT.pack(append_string(grp.get('title','')),fi,len(grp.get('variants',[])),ti,0))
        gtab_rows.append(GALLERY_TAB_FMT.pack(append_string(tab.get('label','')),fg,len(tab['groups'])))
    # audio
    tracks=encode_audio(src,AUDIO_RATE); audio_rows=[]
    for tr in tracks:
        off=len(blob); blob+=tr['adpcm']
        audio_rows.append(AUDIO_FMT.pack(off,len(tr['adpcm']),tr['rate'],1,tr['kind']))
    # OP sections
    op_rows=OP_FMT.pack(op_first_idx,op_counts,5,79650)
    opcues=bytearray()
    for tm,kf in cues:
        opcues+=OPCUE_FMT.pack(int(tm),int(kf)&0xFFFF,0)
    # UI: 4 titles, logo, reserves
    ui_rows=UI_FMT.pack(title_rels[0],title_rels[1],title_rels[2],title_rels[3],logo_img,0,0,0)
    # pack sections
    chartab_bytes=bytearray(struct.pack('<'+'H'*len(chartab),*[ord(c) for c in chartab]))
    text_packed=bytearray((len(codes)*3+1)//2)
    for i,c in enumerate(codes):
        if i&1:
            base=(i-1)*3//2; text_packed[base+1]|=(c>>8)&0x0F; text_packed[base+2]=c&0xFF
        else:
            base=i*3//2; text_packed[base]=(c>>4)&0xFF; text_packed[base+1]=(c&0x0F)<<4
    img_rows=bytearray()
    for im in image_records:
        img_rows+=IMAGE_FMT.pack(im['off'],im['len'],im['mask_off'],im['mask_len'],im['w'],im['h'],im['kind'],im['flags'],0)
    speaker_bytes=bytearray().join(struct.pack('<I',o) for o in speaker_offsets)
    # node_rows need re-pack for node chapter? already built; but node ids string offsets maybe added earlier yes all strings appended before nodes; chapter rows appended strings before nodes; good.
    # but node rows built after chapters? yes chapter rows built before node loop, so string_offsets for ids exists.
    # Build sections
    sections={
      'CHARTAB':chartab_bytes,'TEXT':text_packed,'NODE':bytearray(b''.join(node_rows)),'FRAME':bytearray(b''.join(frame_records)),
      'PICTURE':bytearray(b''.join(picture_records)),'SPRITE':bytearray(b''.join(sprite_records)),'EDGE':bytearray(b''.join(edge_rows)),
      'COND':bytearray(b''.join(expr_rows)),'CHOICE':bytearray(b''.join(choice_rows)),'SET':bytearray(b''.join(set_rows)),
      'FLAG':bytearray(b''.join(flag_records)),'CHAPTER':bytearray(b''.join(chapter_rows)),'ROUTE':bytearray(b''.join(route_rows)),
      'ENDING':bytearray(b''.join(ending_rows)),'GALLERY_TAB':bytearray(b''.join(gtab_rows)),'GALLERY_GROUP':bytearray(b''.join(ggroup_rows)),
      'GALLERY_ITEM':bytearray(b''.join(gitem_rows)),'MEMORY':bytearray(),'SPEAKER':bytearray(speaker_bytes),
      'IMAGE':bytearray(img_rows),'BLOB':bytearray(blob),'AUDIO':bytearray(b''.join(audio_rows)),'UI':bytearray(ui_rows),
      'OP':bytearray(op_rows),'OPCUE':bytearray(opcues),'NODE_LABEL':bytearray(b''.join(node_label_rows)),
    }
    meta_vals=[len(node_ids),len(frame_records),len(picture_records),len(sprite_records),len(edge_rows),len(expr_rows),len(choice_rows),len(set_rows),len(flag_names),len(chapter_rows),len(route_rows),len(ending_rows),len(gtab_rows),len(ggroup_rows),len(gitem_rows),0,len(speakers),len(image_records),len(codes),len(chartab),len(audio_rows),node_index[graph.get('initial','z1111')],ART_W,ART_H,0,0]
    sections['META']=bytearray(META_FMT.pack(*meta_vals))
    counts={n:len(sections[n]) for n in SEC_NAMES}
    # layout
    offset=HEADER.size+SECTION.size*SEC_COUNT
    payloads=[]
    for name in SEC_NAMES:
        offset=(offset+3)&~3; payload=bytes(sections.get(name,b''))
        count={'META':1,'CHARTAB':len(chartab),'TEXT':len(codes),'NODE':len(node_ids),'FRAME':len(frame_records),'PICTURE':len(picture_records),'SPRITE':len(sprite_records),'EDGE':len(edge_rows),'COND':len(expr_rows),'CHOICE':len(choice_rows),'SET':len(set_rows),'FLAG':len(flag_names),'CHAPTER':len(chapter_rows),'ROUTE':len(route_rows),'ENDING':len(ending_rows),'GALLERY_TAB':len(gtab_rows),'GALLERY_GROUP':len(ggroup_rows),'GALLERY_ITEM':len(gitem_rows),'MEMORY':0,'SPEAKER':len(speakers),'IMAGE':len(image_records),'BLOB':0,'AUDIO':len(audio_rows),'UI':1,'OP':1,'OPCUE':len(cues),'NODE_LABEL':len(node_ids)}[name]
        payloads.append((SEC[name],offset,count,len(payload),payload)); offset+=len(payload)
    total=offset; out=bytearray(total)
    HEADER.pack_into(out,0,MAGIC,VERSION,total,SEC_COUNT,0)
    for i,(typ,off,count,size,payload) in enumerate(payloads):
        SECTION.pack_into(out,HEADER.size+i*SECTION.size,typ,0,off,count,size); out[off:off+size]=payload
    out_path.write_bytes(out)
    manifest=dict(
      total_bytes=total,sha256=hashlib.sha256(out).hexdigest(),profile=dict(art_w=ART_W,art_h=ART_H,scene_q=SCENE_Q,sprite_q=SPRITE_Q,alpha_bits=ALPHA_BITS,title_q=TITLE_Q,op_q=OP_Q,op_fps=5,audio_rate=AUDIO_RATE),
      counts=counts,section_sizes={k:len(v) for k,v in sections.items()},image_total_bytes=len(blob),
      image_count_by_kind={str(k):v for k,v in image_count_by_kind.items()},image_bytes_by_kind={str(k):v for k,v in image_bytes_by_kind.items()},
      nodes=len(node_ids),frames=len(frame_records),choices=len(choice_rows),edges=len(edge_rows),exprs=len(expr_rows),flags=len(flag_names),chapters=len(chapter_rows),routes=len(route_rows),endings=len(ending_rows),gallery_tabs=len(gtab_rows),gallery_groups=len(ggroup_rows),gallery_items=len(gitem_rows),speakers=len(speakers),text_codes=len(codes),chartab=len(chartab),op_frames=op_counts,audio_tracks=[{k:v for k,v in tr.items() if k!='adpcm'}|{'bytes':len(tr['adpcm'])} for tr in tracks],
      chapter_entries={'main':[{'node':c['id'],'title':next(cc['title'] for cc in main_ch if cc['id']==c['id'])} for c in main_ch if c['id']!='z9000'],'radio':[{'node':x,'title':x} for x in radio_ids],'extras':[{'node':x,'title':x} for x in rest_ids]},
      route_titles=[r[0] for r in route_defs],flags_list=flag_names,globals_list=sorted(globals_set),first_op_image=op_first_idx,logo_image=logo_img,title_images=title_rels
    )
    if manifest_path:
        manifest_path.parent.mkdir(parents=True,exist_ok=True); manifest_path.write_text(json.dumps(manifest,ensure_ascii=False,indent=1),encoding='utf-8')
    return manifest

if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('--source',type=Path,default=DEFAULT_SRC)
    ap.add_argument('--stage1',type=Path,default=DEFAULT_STAGE1)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--manifest',type=Path)
    args=ap.parse_args()
    m=encode_scope(args.source,args.out,args.manifest,args.stage1)
    print(json.dumps({k:m[k] for k in ('total_bytes','sha256','nodes','frames','choices','edges','chapters','gallery_items','op_frames','audio_tracks')},ensure_ascii=False))
