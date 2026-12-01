#!/usr/bin/env python3
"""Read-only RW5 source -> complete AI Passport graph/media packs.

python tools/nine_pack.py --source <9-nine-rw5> --episode newepisode --out assets/nine/newepisode
No source preprocessing scripts are executed. Source paths are only read.
"""
from __future__ import annotations
import argparse, array, hashlib, io, json, math, re, struct, subprocess, sys, zlib
from pathlib import Path
from PIL import Image, ImageOps

NONE=0xffffffff
EPISODES=('kokoiro','sorairo','haruiro','yukiiro','newepisode')
EPISODE_ID={'kokoiro':1,'sorairo':2,'haruiro':3,'yukiiro':4,'newepisode':5}
COND={'==':1,'!=':2,'<':3,'<=':4,'>':5,'>=':6}
PERSIST={
 'kokoiro':{'loop_my','clear_true','titleBg'},
 'sorairo':{'loop1','clear_true','titleBg','loop_sr','cf_sr'},
 'haruiro':{'loop1','clear_true','titleBg','loop_hk','cf_hk'},
 'yukiiro':{'loop1','clear_true','titleBg','loop_my','loop_sr','cf_sr','loop_hk','cf_hk','loop_na','cf_na'},
}
FEATURE_PROGRESS=1
FEATURE_TITLES=2
FEATURE_GATES=4
FEATURE_ED=8

TITLE_GATES=[
 None,
 ['any',['true','==',1],['clear_true','==',1],['omk','==',1]],
 ['any',['omk','==',1],['cf_omk','==',1],['clear_omk','==',1]],
 ['any',['omk','==',1],['cf_omk','==',1],['clear_omk','==',1]],
 ['any',['omk','==',1],['cf_omk','==',1],['clear_omk','==',1]],
 ['any',['omk','==',1],['cf_omk','==',1],['clear_omk','==',1]],
 ['any',['omk','==',1],['cf_omk','==',1],['clear_omk','==',1]],
]
TITLE_NAMES=['\u6c34\u9762\u6559\u5ba4','\u6a31\u821e','\u4e5d\u6761\u90fd','\u90fd\u5fae\u7b11','\u7ea6\u5b9a','\u82cf\u83f2\u5824\u96c5','\u7ed3\u57ce\u5e0c\u4e9a']


def _ogg_crc_table():
 t=[]
 for i in range(256):
  r=i<<24
  for _ in range(8): r=((r<<1)^0x04c11db7)&0xffffffff if r&0x80000000 else (r<<1)&0xffffffff
  t.append(r)
 return t
_OGG_CRC_TABLE=_ogg_crc_table()
def ogg_crc(data):
 c=0
 for b in data: c=((c<<8)&0xffffffff)^_OGG_CRC_TABLE[((c>>24)^b)&0xff]
 return c
def ogg_info_data(data):
 off=0; pages=0; packets=[]; partial=b''; serial=None; next_seq=0; last_granule=0; eos=False
 while off<len(data):
  if off+27>len(data) or data[off:off+4]!=b'OggS': raise ValueError(f'bad Ogg capture at {off}')
  ver,ht,gran,ser,seq,crc,nseg=struct.unpack_from('<BBQIIIB',data,off+4)
  if ver!=0 or off+27+nseg>len(data): raise ValueError('bad Ogg page header')
  segs=list(data[off+27:off+27+nseg]); hdr=27+nseg; body=sum(segs)
  if off+hdr+body>len(data): raise ValueError('truncated Ogg page')
  page=bytearray(data[off:off+hdr+body]); stored=struct.unpack_from('<I',page,22)[0]; page[22:26]=b'\0\0\0\0'
  if ogg_crc(page)!=stored: raise ValueError(f'Ogg CRC mismatch page {pages}')
  if serial is None: serial=ser; next_seq=seq
  if ser!=serial or seq!=next_seq: raise ValueError('Ogg serial/sequence discontinuity')
  next_seq+=1; pages+=1
  if eos: raise ValueError('Ogg data after EOS')
  if ht&4: eos=True
  if gran!=0xffffffffffffffff and gran>last_granule: last_granule=gran
  p=off+hdr
  for seg in segs:
   partial+=data[p:p+seg]; p+=seg
   if seg<255: packets.append(partial); partial=b''
  off+=hdr+body
 if partial: raise ValueError('truncated Ogg packet')
 if not eos: raise ValueError('Ogg stream has no EOS')
 if len(packets)<3 or packets[0][:8]!=b'OpusHead': raise ValueError('missing OpusHead')
 head=packets[0]
 if len(head)<19 or head[8]!=1: raise ValueError('unsupported OpusHead version')
 channels=head[9]; pre_skip=struct.unpack_from('<H',head,10)[0]; rate=struct.unpack_from('<I',head,12)[0]
 gain=struct.unpack_from('<h',head,16)[0]; mapping=head[18]
 if channels not in (1,2) or mapping!=0 or rate==0: raise ValueError('unsupported Opus channel mapping')
 max_packet=0; max_frame=0; total=0; frames=0
 for q in packets[2:]:
  if not q: continue
  max_packet=max(max_packet,len(q)); toc=q[0]; cfg=toc>>3; code=toc&3
  if code==0: n=1
  elif code in (1,2): n=2
  else: n=q[1]&0x3f if len(q)>1 else 0
  if n==0: raise ValueError('bad Opus packet frame count')
  if cfg<12: frame=48000*[10,20,40,60][cfg&3]//1000
  elif cfg<16: frame=48000*[10,20][cfg&1]//1000
  else: frame=48000*[5,10,20,40][cfg&3]//2000
  samples=frame*n; max_frame=max(max_frame,samples); total+=samples; frames+=n
 return {'data':data,'bytes':len(data),'pages':pages,'packets':len(packets)-2,'serial':serial,'pre_skip':pre_skip,'channels':channels,'input_rate':rate,'gain_q8':gain,'mapping':mapping,'last_granule':last_granule,'max_packet':max_packet,'max_frame_samples':max_frame,'packet_samples':total,'packet_frames':frames}
def ogg_info(path): return ogg_info_data(path.read_bytes())

def js_graph(path):
 text=path.read_text('utf-8')
 if '=' in text:
  return json.loads(text.split('=',1)[1].strip().rstrip(';'))
 raise ValueError('graph.js has no assignment')
def crc(data):return zlib.crc32(data)&NONE
def p32(*v):return struct.pack('<'+'I'*len(v),*(x&NONE for x in v))
def sha(data):return hashlib.sha256(data).hexdigest()
def rd32(data,off):return struct.unpack_from('<I',data,off)[0]
def persistent_keys(src,episode):
 if episode!='newepisode':return set(PERSIST[episode])
 eng=(src/'src/common/engine.js').read_text('utf-8')
 block=eng.split('const PERSISTENT_KEYS =',1)[1].split('};',1)[0]
 return set(re.findall(r'(\w+)\s*:\s*true',block))

class Strings:
 def __init__(self):self.data=bytearray(b'\0');self.offsets={'':0};self.chars=set()
 def add(self,s):
  s=str(s or '');self.chars.update(s)
  if s not in self.offsets:self.offsets[s]=len(self.data);self.data.extend(s.encode('utf-8')+b'\0')
  return self.offsets[s]

class Media:
 def __init__(self,src,quality,op_fps):
  self.src=src;self.quality=quality;self.op_fps=op_fps;self.images=[];self.keys={};self.ops=[];self.audio=[];self.meta=[];self.sources=set()
 def image(self,path,crop=None,sprite=False,size=None):
  if not path:return NONE
  key=(path,tuple(crop) if crop else None,sprite,tuple(size) if size else None)
  if key in self.keys:return self.keys[key]
  f=self.src/'src'/path.lstrip('/')
  if not f.is_file():raise ValueError(f'Missing image: {path}')
  self.sources.add('src/'+path.lstrip('/'))
  with Image.open(f) as im:
   im=im.convert('RGBA' if sprite else 'RGB')
   if crop:im=im.crop(crop)
   if size is None:size=(max(1,round(im.width*320/432)),max(1,round(im.height*180/243))) if sprite else (320,180)
   if not sprite and abs(im.width/im.height-size[0]/size[1])>0.03:
    scaled=ImageOps.contain(im,size,Image.Resampling.LANCZOS);canvas=Image.new('RGB',size);canvas.paste(scaled,((size[0]-scaled.width)//2,(size[1]-scaled.height)//2));im=canvas
   else:im=im.resize(size,Image.Resampling.LANCZOS)
   if sprite:
    pal=im.quantize(colors=192,method=Image.Quantize.FASTOCTREE)
    rgba=pal.convert('RGBA'); colours=rgba.getcolors(maxcolors=256)
    if not colours:raise ValueError('Indexed image >256 colors')
    palette=sorted(colour for _,colour in colours);index={c:i for i,c in enumerate(palette)}
    raw=bytes(index[c] for c in rgba.getdata());blocks=[]
    for y in range(0,im.height,8):blocks.append(zlib.compress(raw[y*im.width:min(im.height,y+8)*im.width],9))
    record={'kind':1,'w':im.width,'h':im.height,'palette':b''.join(bytes(c) for c in palette),'blocks':blocks,'crc':crc(raw)}
   else:
    b=io.BytesIO();im.save(b,'JPEG',quality=self.quality,optimize=True,progressive=False,subsampling=2)
    data=b.getvalue();record={'kind':0,'w':im.width,'h':im.height,'data':data,'crc':crc(data)}
  idx=len(self.images);self.keys[key]=idx;self.images.append(record);self.meta.append({'id':idx,'source':path,'crop':crop,'sprite':sprite,'size':list(size)})
  return idx
 def add_op(self):
  t=json.loads((self.src/'converted/opening/timeline.json').read_text('utf-8'));duration=t['durationMs'];frames=t['frames']
  picked=[];seen=set()
  for i in range(math.ceil(duration*self.op_fps/1000)):
   index=min(len(frames)-1,round(i*t['fps']/self.op_fps))
   if index not in seen:picked.append(frames[index]);seen.add(index)
  if picked[-1] is not frames[-1]:picked.append(frames[-1])
  for i,f in enumerate(picked):
   end=picked[i+1]['atMs'] if i+1<len(picked) else duration
   self.ops.append((self.image(f['src']),int(f['atMs']),int(end-f['atMs'])))
  return {'sourceFrames':len(frames),'outputFrames':len(picked),'sourceFps':t['fps'],'targetFps':self.op_fps,'durationMs':duration}
 def add_audio(self,strings,episode):
  try:
   import imageio_ffmpeg
   ffmpeg=imageio_ffmpeg.get_ffmpeg_exe()
  except ImportError:ffmpeg='ffmpeg'
  names=[('title','title-bgm.opus',True),('ed','opening-bgm.opus',False)]
  for name,file,loop in names:
   source=self.src/f'src/common/{file}'
   if not source.is_file():continue
   self.sources.add(f'src/common/{file}')
   info=ogg_info(source)
   r=subprocess.run([ffmpeg,'-v','error','-i',str(source),'-f','s16le','-ac',str(info['channels']),'-ar',str(info['input_rate']),'-'],capture_output=True,check=True)
   if len(r.stdout)%(2*info['channels']): raise ValueError(f'{file}: PCM byte count not sample aligned')
   valid=len(r.stdout)//(2*info['channels'])
   duration=round(valid*1000/info['input_rate'])
   self.audio.append({'kind':0,'name':strings.add(name),'data':info['data'],'duration':duration,'rate':info['input_rate'],'channels':info['channels'],'pre_skip':info['pre_skip'],'valid_samples':valid,'container_granule':info['last_granule'],'max_packet':info['max_packet'],'max_frame_samples':info['max_frame_samples'],'loop':loop,'source':file,'ogg':info})
 def serialize(self,title_images,title_logo,bundle_id,title_count):
  image_off=128;op_off=image_off+32*len(self.images);audio_off=op_off+12*len(self.ops)
  blob=bytearray(audio_off+64*len(self.audio));records=[]
  for im in self.images:
   off=len(blob)
   if im['kind']==0:blob.extend(im['data'])
   else:
    blocks=im['blocks'];palette=im['palette'];blob.extend(p32(len(palette)//4,8,len(blocks)));blob.extend(palette)
    table=len(blob);blob.extend(b'\0'*(8*len(blocks)))
    for i,b in enumerate(blocks):
     struct.pack_into('<II',blob,table+i*8,len(blob),len(b));blob.extend(b)
   records.append((im['kind'],im['w'],im['h'],off,len(blob)-off,crc(bytes(blob[off:])),0,0))
  for i,r in enumerate(records):struct.pack_into('<8I',blob,image_off+i*32,*r)
  for i,r in enumerate(self.ops):struct.pack_into('<3I',blob,op_off+i*12,*r)
  for i,a in enumerate(self.audio):
   off=len(blob);blob.extend(a['data']);struct.pack_into('<16I',blob,audio_off+i*64,a['kind'],a['name'],off,len(a['data']),a['duration'],a['rate'],a['channels'],crc(a['data']),a['pre_skip'],a['valid_samples'],a['container_granule'],a['max_packet'],a['max_frame_samples'],1 if a['loop'] else 0,a['ogg']['serial'],0)
  fields=[2,len(blob),0,len(self.images),image_off,len(self.ops),op_off,len(self.audio),audio_off]
  fields.extend(title_images+[NONE]*(8-len(title_images)))
  fields.extend([title_logo,title_count,bundle_id]+[0]*10)
  blob[:8]=b'NINEIM1\0';struct.pack_into('<'+'I'*len(fields),blob,8,*fields);struct.pack_into('<I',blob,16,crc(blob))
  return bytes(blob)

IMA_STEPS=(7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767)
IMA_INDEX=(-1,-1,-1,-1,2,4,6,8)
def ima_encode(samples):
 result=bytearray();idx=0
 for pos in range(0,len(samples),256):
  chunk=list(samples[pos:pos+256]);chunk.extend([chunk[-1]]*(256-len(chunk)));pred=chunk[0];result.extend(struct.pack('<hBB',pred,idx,0));nibbles=[]
  for val in chunk[1:]:
   step=IMA_STEPS[idx];delta=val-pred;code=8 if delta<0 else 0;delta=abs(delta);diff=step>>3
   for bit,threshold in ((4,step),(2,step>>1),(1,step>>2)):
    if delta>=threshold:code|=bit;delta-=threshold;diff+=threshold
   pred=max(-32768,min(32767,pred+(-diff if code&8 else diff)));idx=max(0,min(88,idx+IMA_INDEX[code&7]));nibbles.append(code)
  nibbles.append(0)
  result.extend(nibbles[i]|nibbles[i+1]<<4 for i in range(0,256,2))
 return bytes(result)

def pack(source,episode,out,quality,op_fps):
 src=source/f'nine-{episode}-rw5';g=js_graph(src/'src/common/graph.js');s=Strings();media=Media(src,quality,op_fps)
 try:source_sha=subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()
 except subprocess.CalledProcessError:raise ValueError('Source must be a pinned Git checkout')
 title=json.loads((src/'episode.json').read_text('utf-8'))['name'];ep_s=s.add(episode);title_s=s.add(title);sha_s=s.add(source_sha)
 nodes=list(g['nodes']);node_ids={n:i for i,n in enumerate(nodes)}
 persistent=persistent_keys(src,episode)
 for end in g.get('endings',[]):persistent.add(end['id'])
 var_names=[]
 def var(k):
  if k not in var_names:var_names.append(k)
  if len(var_names)>128:raise ValueError('Too many state variables')
  return var_names.index(k)
 for k in sorted(persistent):var(k)
 conds=[];effects=[];edges=[];frames=[];visuals=[];layers=[];visual_map={};blocks=[];block=bytearray();text_raw=0
 def condition(w):
  if not w:return
  if w[0] in ('all','any'):
   for x in w[1:]:condition(x)
   conds.append((7 if w[0]=='all' else 8,0,len(w)-1))
  else:conds.append((COND[w[1]],var(w[0]),int(w[2])))
 def effect(es):
  for k,op,val in es:effects.append((0 if op=='=' else 1,var(k),int(val)))
 def edge(e):
  cf=len(conds);condition(e.get('when'));ef=len(effects);effect(e.get('effects',[]))
  edges.append((node_ids[e['to']] if e['to']!='@end' else NONE,cf,len(conds)-cf,ef,len(effects)-ef,s.add(e.get('text',''))))
 def flush():
  if block:blocks.append(bytes(block));block.clear()
 def text(t):
  nonlocal text_raw
  b=t.encode('utf-8');s.chars.update(t);text_raw+=len(b)
  if len(b)+1>8192:raise ValueError('Single frame >8192 UTF-8 bytes')
  if len(block)+len(b)+1>8192:flush()
  r=(len(blocks),len(block),len(b));block.extend(b+b'\0');return r
 def visual(bg,sp):
  key=json.dumps([bg,sp],ensure_ascii=False,separators=(',',':'))
  if key in visual_map:return visual_map[key]
  first=len(layers)
  if bg:layers.append((media.image(bg),0,0,320,180,255))
  for a in sp:
   if isinstance(a,list):
    body,w,left=a[:3];opacity=a[3] if len(a)>3 and a[3] is not None else 1;patch=a[4] if len(a)>4 else None;h=a[13] if len(a)>13 and a[13] else 243;top=4 if h>=200 else 243-h
    d={'src':body,'width':w,'left':left,'height':h,'top':top,'opacity':opacity}
    if patch:
     for k,v in zip(('patch','patchWidth','patchHeight','patchLeft','patchTop','patchAtlasWidth','patchAtlasHeight','patchImageLeft','patchImageTop'),a[4:13]):d[k]=v
   else:d=a
   w=max(1,round(d['width']*320/432));h=max(1,round(d.get('height',243)*180/243));x=round(d['left']*320/432);y=round(d.get('top',4)*180/243);alpha=round(d.get('opacity',1)*255)
   layers.append((media.image(d['src'],sprite=True,size=(w,h)),x,y,w,h,alpha))
   if d.get('patch'):
    with Image.open(src/'src'/d['patch'].lstrip('/')) as im:iw,ih=im.size
    ax=d['patchAtlasWidth'];ay=d['patchAtlasHeight'];px=-d['patchImageLeft'];py=-d['patchImageTop'];pw=d['patchWidth'];ph=d['patchHeight']
    crop=(round(px*iw/ax),round(py*ih/ay),round((px+pw)*iw/ax),round((py+ph)*ih/ay));ps=(max(1,round(pw*320/432)),max(1,round(ph*180/243)))
    layers.append((media.image(d['patch'],crop=crop,sprite=True,size=ps),round(d['patchLeft']*320/432),round(d['patchTop']*180/243),*ps,alpha))
  i=len(visuals);visuals.append((first,len(layers)-first));visual_map[key]=i;return i
 chapter_names={ch.get('title',ch.get('name','')):i for i,ch in enumerate(g['chapters'])}
 special_node=node_ids.get('n88',NONE) if episode=='newepisode' else NONE;special_cf=0;special_cc=0
 chapters=[]
 for i,ch in enumerate(g['chapters']):
  flags=1 if ch.get('id')=='e08' else 0
  if flags:
   special_cf=len(conds);condition(['any',['true','==',1],['clear_true','==',1],['omk','==',1]]);special_cc=len(conds)-special_cf
  chapters.append((s.add(ch.get('title',ch.get('name',''))),node_ids[ch['node']],s.add(ch.get('preview','')),special_cf if flags else len(conds),special_cc if flags else 0,flags))
 node_records=[]
 for nid in nodes:
  n=g['nodes'][nid];first=len(frames)
  for chunk in n.get('chunks',[]):
   rows=json.loads((src/'src/common/story'/chunk['file'].lstrip('/')).read_text('utf-8'));bg='';sp=[]
   media.sources.add(f'src/common/story/{chunk["file"].lstrip("/")}')
   for f in rows:
    if f.get('kind')=='op':frames.append((1,NONE,NONE,0,0,0));continue
    if 'art' in f:bg=f['art'].get('background','');sp=f['art'].get('sprites',[]);speaker=f.get('speaker','');tx=f.get('text','')
    else:bg=f.get('b',bg);sp=f.get('p',sp);speaker=f.get('s','');tx=f.get('t','')
    tb,to,tl=text(tx);frames.append((0,visual(bg,sp),tb,to,tl,s.add(speaker)))
  if len(frames)-first!=n['count']:raise ValueError(f'{nid}: source count mismatch')
  ef=len(effects);effect(n.get('effects',[]))
  for end in n.get('complete',[]):
   effect([(end,'=',1)])
   if end=='loop1' and episode=='kokoiro':effect([('loop_my','=',1)])
   if end=='true':effect([('clear_true','=',1),('clear','=',1)])
   if end=='omk':effect([('cf_omk','=',1),('clear_omk','=',1)])
  ec=len(effects)-ef;nf=len(edges)
  for e in n.get('nexts',[]):edge(e)
  nc=len(edges)-nf;cf=len(edges)
  for e in n.get('choices',[]):edge(e)
  node_records.append((first,n['count'],ef,ec,nf,nc,cf,len(edges)-cf,s.add(n.get('title','')),chapter_names.get(n.get('chapter',''),NONE),s.add(nid),s.add(n.get('script','')+':'+n.get('label',''))))
 flush()
 endings=[(s.add(e['name']),var(e['id']),s.add(e.get('description',''))) for e in g.get('endings',[])]
 gallery=[];groups=json.loads((src/'converted/gallery.json').read_text('utf-8'))
 for i,group in enumerate(groups):
  for v in group['variants']:gallery.append((s.add(v['name']),media.image(v['src']),i))
 title_count=7 if episode=='newepisode' else 3
 title_images=[media.image(f'/common/ui/title-bg{i}.jpg') for i in range(1,title_count+1)]
 with Image.open(src/'src/common/ui/title-logo.png') as im:logo_size=(max(1,round(im.width*min(1,180/im.height,160/im.width))),max(1,round(im.height*min(1,180/im.height,160/im.width))))
 title_logo=media.image('/common/ui/title-logo.png',sprite=True,size=logo_size)
 op_report=media.add_op();media.add_audio(s,episode)
 titles=[]
 for i in range(title_count):
  gate=TITLE_GATES[i] if episode=='newepisode' and i<len(TITLE_GATES) else None
  cf=len(conds)
  if gate:condition(gate)
  name=TITLE_NAMES[i] if episode=='newepisode' and i<len(TITLE_NAMES) else f'Title {i+1}'
  titles.append((s.add(name),title_images[i],cf,len(conds)-cf))
 variables=[(s.add(k),1 if k in persistent else 0) for k in var_names]
 manifest=source_sha+'\n'+episode+'\n'+sha((src/'src/common/graph.js').read_bytes())+'\n'+sha((src/'episode.json').read_bytes())
 for rel in sorted(media.sources):manifest+='\n'+rel+'\n'+sha((src/rel).read_bytes())
 bundle_id=crc(manifest.encode('utf-8'))
 image_blob=media.serialize(title_images,title_logo,bundle_id,title_count)
 image_crc=rd32(image_blob,16)
 blob=bytearray(256);header=[2,0,0,ep_s,title_s,sha_s,node_ids[g['start']]]
 for table,size in ((node_records,12),(frames,6),([(0,0,len(b),crc(b)) for b in blocks],4),(visuals,2),(layers,6),(variables,2),(conds,3),(effects,3),(edges,6),(chapters,6),(endings,3),(gallery,3)):
  header.extend((len(table),len(blob)))
  for r in table:blob.extend(p32(*r))
 titles_off=len(blob)
 for r in titles:blob.extend(p32(*r))
 strings_off=len(blob);header.extend((strings_off,len(s.data)));blob.extend(s.data)
 header.extend([bundle_id,FEATURE_PROGRESS|FEATURE_TITLES|FEATURE_GATES|FEATURE_ED,title_count,titles_off,image_crc,len(groups),special_node,special_cf,special_cc]+[0]*20)
 block_table=header[12]
 for i,b in enumerate(blocks):
  compressed=zlib.compress(b,9);struct.pack_into('<4I',blob,block_table+i*16,len(blob),len(compressed),len(b),crc(b));blob.extend(compressed)
 blob[:8]=b'NINESC1\0';header[1]=len(blob);struct.pack_into('<'+'I'*len(header),blob,8,*header);struct.pack_into('<I',blob,16,crc(blob))
 out.mkdir(parents=True,exist_ok=True)
 (out/'nine_script.bin').write_bytes(blob);(out/'nine_images.bin').write_bytes(image_blob)
 (out/'nine_symbols.txt').write_text(''.join(sorted(s.chars-set('\r\n\t'))),encoding='utf-8')
 report={'episode':episode,'episodeId':EPISODE_ID[episode],'title':title,'sourceCommit':source_sha,'bundleId':bundle_id,'scriptBytes':len(blob),'imageMediaBytes':len(image_blob),'totalPackBytes':len(blob)+len(image_blob),'nodes':len(nodes),'frames':len(frames),'textFrames':sum(f[0]==0 for f in frames),'opFrames':sum(f[0]==1 for f in frames),'textBytes':text_raw,'textBlocks':len(blocks),'maxTextBlock':max(map(len,blocks)),'variables':len(var_names),'visuals':len(visuals),'layers':len(layers),'images':len(media.images),'galleryVariants':len(gallery),'galleryGroups':len(groups),'chapters':len(chapters),'endings':len(endings),'titles':len(titles),'specialNode':special_node,'specialGateConditions':special_cc,'opening':op_report,'ed':op_report,'edRole':'ED movie (source uses opening/opening.js filenames)','audio':[{'name':a['name'],'durationMs':a['duration'],'bytes':len(a['data']),'rate':a['rate'],'channels':a['channels'],'preSkip':a['pre_skip'],'validSamples':a['valid_samples'],'containerGranule':a['container_granule'],'maxPacket':a['max_packet'],'maxFrameSamples':a['max_frame_samples'],'loop':a['loop'],'source':a['source']} for a in media.audio],'audioCodec':'opus','audioSourceCodec':'opus','jpegQuality':quality,'scriptSha256':sha(blob),'imageSha256':sha(image_blob),'imageCrc':image_crc,'maxImageBlockRaw':max((im['w']*min(8,im['h']) for im in media.images if im['kind']==1),default=0),'imageSources':media.meta,'sourceFiles':sorted(media.sources)}
 (out/'nine_pack_report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
 print(json.dumps({k:v for k,v in report.items() if k not in ('imageSources','sourceFiles')},ensure_ascii=False))
 return report

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--episode',choices=EPISODES,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--jpeg-quality',type=int,default=38);p.add_argument('--op-fps',type=float,default=3)
 a=p.parse_args();pack(a.source,a.episode,a.out,a.jpeg_quality,a.op_fps)
if __name__=='__main__':main()
