"""Exercise the production offline placement against a forward pixel oracle."""
import importlib.util
from pathlib import Path
import unittest
from types import SimpleNamespace
import numpy as np

spec = importlib.util.spec_from_file_location('mahoyo_pack', Path(__file__).resolve().parents[1]/'tools/mahoyo_pack.py')
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)

def forward_first(sp, body, face):
    # Enumerate the body and the face viewport exactly as two independent layers.
    # No inverse slice/intersection formula is shared with the production helper.
    ys=[]
    for y in range(body.shape[0]):
        for x in range(body.shape[1]):
            if body[y,x]:ys.append(sp['top']+y)
    if sp['patch'] and sp['face'] != 0xffff:
        for y in range(sp['patch_h']):
            for x in range(sp['patch_w']):
                ix=x-sp['img_left'];iy=y-sp['img_top']
                if 0<=iy<face.shape[0] and 0<=ix<face.shape[1] and face[iy,ix]:
                    ys.append(sp['patch_top']+y)
    return min(ys) if ys else pack.STAGE_H

class Bounds(unittest.TestCase):
    def test_body_and_selected_face_have_one_translation(self):
        rng=np.random.default_rng(2601126)
        for _ in range(500):
            body=rng.random((11,9))<0.1
            face=rng.random((9,13))<0.1
            sp={'src':0,'top':int(rng.integers(-20,20)),
                'patch':int(rng.integers(0,2)), 'face':0,
                'patch_left':-2,'patch_top':int(rng.integers(-25,25)),
                'patch_w':int(rng.integers(0,17)), 'patch_h':int(rng.integers(0,14)),
                'img_left':int(rng.integers(-17,17)), 'img_top':int(rng.integers(-14,14))}
            media=SimpleNamespace(port_alpha=[body],face_alpha=[face])
            old=forward_first(sp,body,face)
            shift=pack.portrait_top_shift(sp,media,14)
            self.assertEqual(shift,max(0,14-old))
            original_atlas=(sp['img_left'],sp['img_top'])
            relation=sp['patch_top']-sp['top']
            sp['top']+=shift
            if sp['patch']:sp['patch_top']+=shift
            self.assertGreaterEqual(forward_first(sp,body,face),14)
            self.assertEqual((sp['img_left'],sp['img_top']),original_atlas)
            if sp['patch']:self.assertEqual(sp['patch_top']-sp['top'],relation)

    def test_transparent_padding_is_not_a_head(self):
        body=np.zeros((30,8),dtype=bool);body[22:24,3]=True
        media=SimpleNamespace(port_alpha=[body],face_alpha=[])
        sp={'src':0,'top':-6,'patch':0,'face':0xffff}
        self.assertEqual(pack.portrait_top_shift(sp,media,14),0)
        body[0,3]=True
        self.assertEqual(pack.portrait_top_shift(sp,media,14),20)

    def test_face_outside_its_viewport_does_not_shift_body(self):
        body=np.zeros((20,5),dtype=bool);body[15,2]=True
        face=np.ones((12,10),dtype=bool)
        media=SimpleNamespace(port_alpha=[body],face_alpha=[face])
        sp={'src':0,'top':0,'patch':1,'face':0,'patch_w':10,'patch_h':12,
            'patch_top':-90,'img_left':-100,'img_top':0}
        self.assertEqual(pack.portrait_top_shift(sp,media,14),0)

if __name__=='__main__':unittest.main()
