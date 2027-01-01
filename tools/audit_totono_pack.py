#!/usr/bin/env python3
from __future__ import annotations
import argparse, hashlib, json, struct, sys
from pathlib import Path

ROOT=Path(__file__).resolve().parent.parent
SRC=ROOT/"build/upstream-totono/src/common"
STAGE1=ROOT/"tools/data"
SEC_NAMES=["META","CHARTAB","TEXT","NODE","FRAME","PICTURE","SPRITE","EDGE","COND","CHOICE","SET","FLAG","CHAPTER","ROUTE","ENDING","GALLERY_TAB","GALLERY_GROUP","GALLERY_ITEM","MEMORY","SPEAKER","IMAGE","BLOB","AUDIO","UI","OP","OPCUE","NODE_LABEL"]

def parse_pack(path):
    b=Path(path).read_bytes()
    magic,ver,total,nsec,flags=struct.unpack_from('<8sIIHH',b,0)
    assert magic==b'TTPK01\0\0' and ver==1 and total==len(b) and nsec==27
    secs={}
    for i in range(nsec):
        typ,fl,off,cnt,size=struct.unpack_from('<HHIII',b,20+16*i); secs[SEC_NAMES[typ]]=(off,cnt,size)
    meta=dict(zip(['node_count','frame_count','picture_count','sprite_count','edge_count','cond_count','choice_count','set_count','flag_count','chapter_count','route_count','ending_count','gallery_tab_count','gallery_group_count','gallery_item_count','memory_count','speaker_count','image_count','text_codes','chartab_count','audio_count','initial_node','art_w','art_h','reserved0','reserved1'],struct.unpack_from('<22I4H',b,secs['META'][0])))
    tab=struct.unpack_from('<'+'H'*secs['CHARTAB'][1],b,secs['CHARTAB'][0])
    text_off=secs['TEXT'][0]
    def code_at(idx):
        if idx%2==0:
            p=idx*3//2; return (b[text_off+p]<<4)|(b[text_off+p+1]>>4)
        p=idx*3//2; return ((b[text_off+p]&0xF)<<8)|b[text_off+p+1]
    def txt(off,count=None):
        out=[]; i=0
        while off+i<meta['text_codes']:
            c=code_at(off+i)
            if c==0 and count is None: break
            if count is not None and i>=count: break
            if c: out.append(chr(tab[c-1]))
            i+=1
        return ''.join(out)
    nodes=[]
    for i in range(meta['node_count']):
        v=struct.unpack_from('<IIHI'+'H'*11+'BB',b,secs['NODE'][0]+i*38)
        nodes.append(dict(id=txt(v[0]),frame_first=v[1],frame_count=v[2],text_base=v[3],edge_first=v[4],edge_count=v[5],choice_first=v[6],choice_count=v[7],set_first=v[8],set_count=v[9],complete_first=v[10],complete_count=v[11],chapter=v[12],route=v[13],ending=v[14]))
    frames=[struct.unpack_from('<IHHHBB',b,secs['FRAME'][0]+i*12) for i in range(meta['frame_count'])]
    sprites=[struct.unpack_from('<HHhhhhHHBBH',b,secs['SPRITE'][0]+i*20) for i in range(meta['sprite_count'])]
    pictures=[struct.unpack_from('<HBB5H',b,secs['PICTURE'][0]+i*14) for i in range(meta['picture_count'])]
    edges=[struct.unpack_from('<HBBHHHBBhHHBBhH',b,secs['EDGE'][0]+i*24) for i in range(meta['edge_count'])]
    conds=[struct.unpack_from('<BBh',b,secs['COND'][0]+i*4) for i in range(meta['cond_count'])]
    choices=[struct.unpack_from('<IHHBBHBBhHHBBhH',b,secs['CHOICE'][0]+i*26) for i in range(meta['choice_count'])]
    flags=[]
    for i in range(meta['flag_count']):
        off,init,fl,pad=struct.unpack_from('<IBBH',b,secs['FLAG'][0]+i*8); flags.append(dict(name=txt(off),global_=bool(fl&1)))
    chapters=[struct.unpack_from('<IHHBB',b,secs['CHAPTER'][0]+i*10) for i in range(meta['chapter_count'])]
    routes=[struct.unpack_from('<IHHHH',b,secs['ROUTE'][0]+i*12) for i in range(meta['route_count'])]
    endings=[struct.unpack_from('<IIHHI',b,secs['ENDING'][0]+i*16) for i in range(meta['ending_count'])]
    gtab=[struct.unpack_from('<IHH',b,secs['GALLERY_TAB'][0]+i*8) for i in range(meta['gallery_tab_count'])]
    ggrp=[struct.unpack_from('<IHHBB',b,secs['GALLERY_GROUP'][0]+i*10) for i in range(meta['gallery_group_count'])]
    gitem=[struct.unpack_from('<HI',b,secs['GALLERY_ITEM'][0]+i*6) for i in range(meta['gallery_item_count'])]
    images=[struct.unpack_from('<IIIIHHBBH',b,secs['IMAGE'][0]+i*24) for i in range(meta['image_count'])]
    audio=[struct.unpack_from('<IIHBB',b,secs['AUDIO'][0]+i*12) for i in range(meta['audio_count'])]
    ui=struct.unpack_from('<8H',b,secs['UI'][0])
    op=struct.unpack_from('<IHHI',b,secs['OP'][0])
    opcues=[struct.unpack_from('<IHH',b,secs['OPCUE'][0]+i*8) for i in range(secs['OPCUE'][1])]
    speakers=[txt(struct.unpack_from('<I',b,secs['SPEAKER'][0]+i*4)[0]) for i in range(meta['speaker_count'])]
    blob_off=secs['BLOB'][0]; blob_data=b[blob_off:blob_off+secs['BLOB'][2]]
    return dict(blob=blob_data,pack_len=len(b),secs=secs,meta=meta,nodes=nodes,frames=frames,sprites=sprites,pictures=pictures,edges=edges,conds=conds,choices=choices,flags=flags,chapters=chapters,routes=routes,endings=endings,gtab=gtab,ggrp=ggrp,gitem=gitem,images=images,audio=audio,ui=ui,op=op,opcues=opcues,speakers=speakers,txt=txt)

def main():
    global SRC, STAGE1
    ap=argparse.ArgumentParser(); ap.add_argument('--pack',required=True); ap.add_argument('--out')
    ap.add_argument('--source',type=Path,default=SRC); ap.add_argument('--stage1',type=Path,default=STAGE1)
    args=ap.parse_args(); SRC=args.source; STAGE1=args.stage1
    P=parse_pack(args.pack); txt=P['txt']; meta=P['meta']
    graph=json.loads((SRC/'graph.js').read_text(encoding='utf-8').split('=',1)[1].strip().rstrip(';'))
    gallery=json.loads((SRC/'gallery.txt').read_text(encoding='utf-8'))
    reach=json.loads((STAGE1/'reachability.json').read_text(encoding='utf-8')); unreach=set(reach['strictNewGame']['unreachableNodeList'])
    errors=[]
    node_by_id={n['id']:i for i,n in enumerate(P['nodes'])}
    if set(node_by_id)!=set(graph['nodes']): errors.append('node id set mismatch')
    total_frames=0; total_chars=0; frame_hash=hashlib.sha256(); mism=0
    for nid,n in graph['nodes'].items():
        if nid not in node_by_id: errors.append('missing node '+nid); continue
        pi=P['nodes'][node_by_id[nid]]
        # frames
        src_frames=[]
        for ch in n['chunks']: src_frames += json.loads((SRC/'story'/ch['file']).read_text(encoding='utf-8'))
        if pi['frame_count']!=len(src_frames): errors.append(f'{nid} frame count {pi["frame_count"]} != {len(src_frames)}')
        for j,fr in enumerate(src_frames):
            if j>=pi['frame_count']: break
            text_off,text_len,pic,spk,fl,pad=P['frames'][pi['frame_first']+j]
            got=txt(pi['text_base']+text_off,text_len)
            want=(fr.get('t','') or '')
            if got!=want:
                mism+=1
                if mism<=5: errors.append(f'{nid} frame {j} text mismatch got={got[:20]!r} want={want[:20]!r}')
            ws=fr.get('s','') or ''
            gs=P['speakers'][spk] if spk<len(P['speakers']) else '?'
            if gs!=ws: errors.append(f'{nid} frame {j} speaker {gs!r} != {ws!r}')
            if bool(fl&1)!=(j in set(n.get('ops') or [])): errors.append(f'{nid} frame {j} op flag')
            total_frames+=1; total_chars+=len(want); frame_hash.update((want+'\0'+ws).encode('utf-8'))
        # choices/edges counts & texts/targets
        if pi['choice_count']!=len(n.get('choices') or []): errors.append(f'{nid} choice count')
        for j,c in enumerate(n.get('choices') or []):
            if j>=pi['choice_count']: break
            rec=P['choices'][pi['choice_first']+j]
            ctext=txt(rec[0]); cto=rec[1]
            if ctext!=c.get('text',''): errors.append(f'{nid} choice {j} text {ctext!r} != {c.get("text","")!r}')
            target_node=P['nodes'][cto]['id'] if cto<meta['node_count'] else c.get('to')
            if c.get('to')=='@end':
                if cto!=0xFFFF: errors.append(f'{nid} choice {j} end target')
            elif target_node!=c.get('to'): errors.append(f'{nid} choice {j} target {target_node} != {c.get("to")}')
        if pi['edge_count']!=len(n.get('next') or []): errors.append(f'{nid} edge count')
        for j,e in enumerate(n.get('next') or []):
            if j>=pi['edge_count']: break
            erec=P['edges'][pi['edge_first']+j]; eto=erec[0]
            if e.get('to')=='@end':
                if eto!=0xFFFF: errors.append(f'{nid} edge {j} end target')
            else:
                target_node=P['nodes'][eto]['id'] if eto<meta['node_count'] else None
                if target_node!=e.get('to'): errors.append(f'{nid} edge {j} target {target_node} != {e.get("to")}')
    # endings
    if len(P['endings'])!=len(graph['endings']): errors.append('ending count')
    for j,e in enumerate(graph['endings']):
        title=txt(P['endings'][j][0]); node_id=P['nodes'][P['endings'][j][2]]['id']
        if title!=e['title'] or node_id!=e['node']: errors.append(f'ending {j} mismatch {title} {node_id}')
    # chapter coverage: BFS from all chapters + initial
    seen=set(); stack=[P['meta']['initial_node']]+[ch[1] for ch in P['chapters']]
    while stack:
        u=stack.pop()
        if u>=meta['node_count'] or u in seen: continue
        seen.add(u); nd=P['nodes'][u]
        for k in range(nd['edge_count']): stack.append(P['edges'][nd['edge_first']+k][0])
        for k in range(nd['choice_count']): stack.append(P['choices'][nd['choice_first']+k][1])
    if len(seen)!=meta['node_count']: errors.append(f'chapter coverage {len(seen)}/{meta["node_count"]}')
    # gallery
    gsrc=gallery['tabs']
    if len(P['gtab'])!=len(gsrc): errors.append('gallery tab count')
    gi=0; gcount=0
    for ti,tab in enumerate(gsrc):
        if txt(P['gtab'][ti][0])!=tab['label']: errors.append(f'gallery tab {ti} label')
        for grp in tab['groups']:
            if txt(P['ggrp'][gi][0])!=grp['title']: errors.append(f'gallery group {gi} label')
            if P['ggrp'][gi][2]!=len(grp['variants']): errors.append(f'gallery group {gi} count')
            for vi in range(P['ggrp'][gi][2]):
                if P['gitem'][P['ggrp'][gi][1]+vi][0]>=meta['image_count']: errors.append('gallery image idx')
            gcount+=P['ggrp'][gi][2]; gi+=1
    if gi!=meta['gallery_group_count'] or gcount!=meta['gallery_item_count']: errors.append('gallery totals')
    # audio/op/ui/images
    if meta['audio_count']!=2: errors.append('audio count')
    for i,(off,l,rate,ch,kind) in enumerate(P['audio']):
        if rate!=8000 or ch!=1 or off+l>len(P['blob']): errors.append(f'audio {i} invalid')
    if meta['image_count']!=529+450+5+393: errors.append(f'image count {meta["image_count"]}')
    for i,(off,l,moff,mlen,w,h,kind,flags,pad) in enumerate(P['images']):
        if off+l>len(P['blob']) or (mlen and moff+mlen>len(P['blob'])): errors.append(f'image {i} bounds')
        if P['blob'][off:off+2]!=b'\xff\xd8': errors.append(f'image {i} not jpeg')
    if P['op'][1]!=393 or P['op'][2]!=5 or P['op'][3]!=79650: errors.append(f'op meta {P["op"]}')
    if len(P['opcues'])!=393: errors.append('op cue count')
    if max(P['ui'][:5])>=meta['image_count']: errors.append('ui image index')
    # report
    rep=dict(pack=args.pack,total_bytes=P['pack_len'],sha256=hashlib.sha256(Path(args.pack).read_bytes()).hexdigest(),meta=meta,
      frames_checked=total_frames,chars_checked=total_chars,frame_hash=frame_hash.hexdigest(),text_mismatches=mism,
      speakers=P['speakers'],flags=len(P['flags']),chapters=len(P['chapters']),
      chapter_entry_nodes=[P['nodes'][ch[1]]['id'] for ch in P['chapters']],
      routes=[txt(r[0]) for r in P['routes']],gallery_groups=len(P['ggrp']),gallery_items=gcount,
      images=meta['image_count'],op_frames=P['op'][1],op_duration_ms=P['op'][3],audio_tracks=[dict(off=a[0],len=a[1],rate=a[2],kind=a[4]) for a in P['audio']],
      coverage_nodes=len(seen),errors=errors[:40],ok=not errors)
    if args.out: Path(args.out).write_text(json.dumps(rep,ensure_ascii=False,indent=1),encoding='utf-8')
    print(json.dumps({k:rep[k] for k in ('total_bytes','frames_checked','chars_checked','chapters','gallery_items','images','op_frames','coverage_nodes','ok')},ensure_ascii=False))
    if errors:
        print('\n'.join(errors[:20])); sys.exit(1)
if __name__=='__main__': main()
