#!/usr/bin/env python3
from __future__ import annotations
import hashlib, json, os, struct
from pathlib import Path
from fontTools.ttLib import TTFont
ROOT=Path(__file__).resolve().parent.parent
SRC=Path(os.environ.get('TOTONO_SRC', ROOT/'build/upstream-totono/src/common'))
OUT=Path(os.environ.get('TOTONO_EVIDENCE_OUT', ROOT/'build/totono-evidence'))
def main():
    cmap=set(TTFont(SRC/'totono-text.ttf').getBestCmap())
    chars=set()
    for p in (SRC/'story').rglob('*.txt'):
        arr=json.loads(p.read_text(encoding='utf-8'))
        for f in arr:
            for k in ('t','s'): chars.update(ord(c) for c in (f.get(k,'') or ''))
    graph=json.loads((SRC/'graph.js').read_text(encoding='utf-8').split('=',1)[1].strip().rstrip(';'))
    for c in graph['chapters']:
        for k in ('title','route'): chars.update(ord(c) for c in c.get(k,''))
    for e in graph['endings']: chars.update(ord(c) for c in e.get('title',''))
    gallery=json.loads((SRC/'gallery.txt').read_text(encoding='utf-8'))
    for tab in gallery['tabs']:
        chars.update(ord(c) for c in tab.get('label',''))
        for g in tab['groups']: chars.update(ord(c) for c in g.get('title',''))
    for p in (ROOT/'main').rglob('*.c'):
        s=p.read_text(encoding='utf-8',errors='ignore')
        import re
        for lit in re.findall(r'"(?:[^"\\]|\\.)*"',s): chars.update(ord(c) for c in lit)
    printable={c for c in chars if c>=32}
    missing=sorted(c for c in printable if c not in cmap)
    syms=set()
    for line in (ROOT/'assets/fonts/air_cjk_symbols.txt').read_text(encoding='utf-8').splitlines():
        if not line.startswith('#'): syms.update(c for c in line if c not in '\r\n\t')
    symbols=''.join(sorted(syms,key=ord))
    freport=json.loads((ROOT/'assets/fonts/totono-font-report.json').read_text(encoding='utf-8'))
    pack=ROOT/'main/air_data/air_pack.bin'; b=pack.read_bytes()
    magic,ver,total,nsec,fl=struct.unpack_from('<8sIIHH',b,0); secs={}
    for i in range(nsec):
        typ,flags,off,cnt,size=struct.unpack_from('<HHIII',b,20+16*i); secs[typ]=(off,cnt,size)
    audio=[struct.unpack_from('<IIHBB',b,secs[22][0]+i*12) for i in range(secs[22][1])]
    op=struct.unpack_from('<IHHI',b,secs[24][0])
    cues=secs[25][1]
    out={
      'font':{'source_cmap':len(cmap),'corpus_printable_codepoints':len(printable),'missing_count':len(missing),'missing':[f'U+{c:04X}' for c in missing[:20]],
              'symbols_file_codepoints':len(symbols),'generated_glyphs':freport['glyphs'],'fallback_glyphs':freport['fallback_glyphs'],'missing_glyphs_report':freport['missing_glyphs'],'bitmap_bytes':freport['bitmap_bytes'],'font_c_bytes':(ROOT/'assets/fonts/air_cjk_16.c').stat().st_size},
      'pack':{'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest(),'magic':magic.decode('ascii','replace'),'version':ver,'sections':len(secs)},
      'op':{'frames':op[1],'fps':op[2],'duration_ms':op[3],'cues':cues,'first_image':op[0]},
      'audio':[{'bytes':a[1],'rate':a[2],'channels':a[3],'kind':a[4],'adpcm_blocks':a[1]//1028,'divisible_1028':a[1]%1028==0} for a in audio]
    }
    assert not missing and out['font']['fallback_glyphs']==0 and out['font']['missing_glyphs_report']==0
    assert out['op']['frames']==393 and out['op']['fps']==5 and out['op']['duration_ms']==79650 and cues==393
    assert len(audio)==2 and all(a[2]==8000 and a[3]==1 and a[1]%1028==0 for a in audio)
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/'font-media-check.json').write_text(json.dumps(out,ensure_ascii=False,indent=1),encoding='utf-8')
    print(json.dumps(out,ensure_ascii=False))
if __name__=='__main__': main()
