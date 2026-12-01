"""Compare production C packet reconstruction with the offline packet hashes."""
import hashlib,json,struct,sys
from pathlib import Path
if len(sys.argv)!=3:raise SystemExit('usage: check_audio_envelope.py dump pack.json')
b=Path(sys.argv[1]).read_bytes();m=json.loads(Path(sys.argv[2]).read_text())
expected=m.get('offline_storage',{}).get('audio',{}).get('reconstructed_packet_sha256_by_track')
if not expected:
    print('NOTE: packet SHA oracle absent for this legacy pack');raise SystemExit(0)
pos=0
for t,want in enumerate(expected):
    track,packets,samples,rate,pre=struct.unpack_from('<5I',b,pos);pos+=20
    assert track==t and packets==m['audio_packets'][t] and samples==m['audio_samples'][t]
    assert rate==48000 and pre==m['audio_pre_skip'][t]
    start=pos
    for i in range(packets):
        n=struct.unpack_from('<H',b,pos)[0];pos+=2
        assert n and pos+n<=len(b);pos+=n
    assert hashlib.sha256(b[start:pos]).hexdigest()==want
assert pos==len(b)
print('production audio packets: all tracks BYTE-EXACT')
