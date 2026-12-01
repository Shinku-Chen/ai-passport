import hashlib,importlib.util,struct,unittest,zlib
from pathlib import Path
from types import SimpleNamespace
import numpy as np
spec=importlib.util.spec_from_file_location('storage',Path(__file__).resolve().parents[1]/'tools/mahoyo_storage.py')
s=importlib.util.module_from_spec(spec);spec.loader.exec_module(s)

class Storage(unittest.TestCase):
    def test_audio_packets_byte_exact_and_tracks_stay_separate(self):
        packets=[b'\xf8\x11\x22',b'\x78\x33\x44\x55']
        sec={'AUDT':struct.pack('<HH',1,2)+struct.pack('<7I',0,3,0,1,100,48000,0)+struct.pack('<7I',3,4,2,1,101,48000,1),
             'AUDI':struct.pack('<HH',3,4),'AUDP':b''.join(packets)}
        stats=s.compact_audio(sec)
        self.assertEqual(struct.unpack_from('<H',sec['AUDT'])[0],2)
        self.assertEqual(sec['AUDI'],b'\x83\x04')
        self.assertEqual(sec['AUDP'],b'\x11\x22\x33\x44\x55')
        self.assertEqual(struct.unpack_from('<7I',sec['AUDT'],32),(2,3,1,1,101,48000,1))
        expected=[hashlib.sha256(struct.pack('<H',len(p))+p).hexdigest() for p in packets]
        self.assertEqual(stats['reconstructed_packet_sha256_by_track'],expected)
        self.assertEqual(stats['saved_bytes'],4)

    def test_unrepresentable_audio_is_rejected_without_partial_mutation(self):
        for packet in [b'\xff\x11',b'\xf8',b'\xf8'+b'\x00'*127]:
            sec={'AUDT':struct.pack('<HH7I',1,1,0,len(packet),0,1,100,48000,0),
                 'AUDI':struct.pack('<H',len(packet)),'AUDP':packet}
            old=dict(sec)
            with self.assertRaises(ValueError):s.compact_audio(sec)
            self.assertEqual(sec,old)

    def test_column_storage_and_unused_alpha_preserve_visible_samples(self):
        pal=bytearray(64);pal[3]=15
        # Palette0 predicts opaque; clearing must use a cancelling residual.
        codes=np.array([[0xf1,0x72,0x03],[0xf4,0x15,0xf6]],np.uint8)
        raw=b'MIR'+struct.pack('<BHH',16,3,2)+pal+codes.tobytes();blob=zlib.compress(raw,9)
        spr=struct.pack('<HHHhhBBHHhhhhH',0,3,2,-1,0,255,0,0,0,0,0,0,0,65535)
        sb=zlib.compress(spr,9)
        sec={'PIMG':blob,'FIMG':b'', 'SPCZ':struct.pack('<HHHHIHHI',1,1,512,0,0,len(sb),1,zlib.crc32(spr))+sb}
        media=SimpleNamespace(port_records=[(0,len(blob),3,2)],face_records=[],port_index={'dummy':0},face_index={})
        s.optimize_indexed(sec,media,{'dummy':'transpose'},lambda r:zlib.compress(r,9),3,2)
        got=zlib.decompress(sec['PIMG'])
        self.assertEqual(got[:3],b'MIV')
        decoded=np.frombuffer(got,np.uint8,offset=72).reshape(3,2).T
        self.assertTrue(np.array_equal(decoded[:,1:],codes[:,1:]))
        for code in decoded[:,0]:self.assertEqual(((int(code)>>4)+15)&15,0)

if __name__=='__main__':unittest.main()
