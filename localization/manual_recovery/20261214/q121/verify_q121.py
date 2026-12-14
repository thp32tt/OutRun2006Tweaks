"""Independently exercise stored pixels for two original fixtures and a proposed Q121 DDS."""
import hashlib
import sys
import unittest
from pathlib import Path

import numpy as np

# x y X Y in READABLE coordinates; five distinct unambiguous idle-state cells only.
CELLS={
    'Maximum Speed':(940,562,1370,625),
    'Transmission':(1254,780,1774,843),
    'For Experts (standalone)':(1804,761,2219,870),
    'Normal difficult':(2613,755,3285,864),
    'Select car setting':(2489,1263,3394,1367),
}
def load(f):
    require=Path(f).read_bytes()
    return require[:128],np.frombuffer(require,np.uint8,offset=128).reshape((4096,4096,4))[::-1]

class TestQ121(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sh,cls.s=load(SRC)
        cls.ph,cls.p=load(PRIOR)
        cls.ch,cls.c=load(CANDIDATE)

    def test_input_identity_and_old_holds(self):
        self.assertEqual(hashlib.sha256(SRC.read_bytes()).hexdigest(),'f7847db97bedbe2168d545664b39eea77367a667dad6dbd95646888c241d4b3e')
        self.assertEqual(hashlib.sha256(PRIOR.read_bytes()).hexdigest(),'aaafac5ed2fd21f19473d91b3efab1116ac710d7dff95c5d66784266609f8f92')
        for x,y,X,Y in CELLS.values():
            self.assertTrue(np.array_equal(self.s[y:Y,x:X],self.p[y:Y,x:X]))

    def test_original_english_mask_is_gone_and_positive_margin(self):
        for label,(x,y,X,Y) in CELLS.items():
            with self.subTest(label=label):
                before=self.s[y:Y,x:X,:]
                after=self.c[y:Y,x:X,:]
                self.assertFalse(np.array_equal(before,after))
                iy,ix=(after[...,3]>0).nonzero()
                self.assertGreater(min(iy.min(),ix.min(),Y-y-iy.max()-1,X-x-ix.max()-1),0)
                self.assertGreaterEqual(np.ptp(iy)+1,(Y-y)*0.82)
                self.assertTrue((after[(before[...,3]>0)&(after[...,3]==0)]==0).all())
                protected=(before[...,3]==0)&(after[...,3]==0)
                self.assertTrue(np.array_equal(before[protected],after[protected]))

    def test_source_black_info_styles(self):
        for name in ['Transmission','Maximum Speed']:
            x,y,X,Y=CELLS[name]
            box=self.c[y:Y,x:X,:]
            self.assertTrue((box[box[...,3]>0,:3]==0).all())
            self.assertTrue((box[...,3]>240).any())

    def test_normal_and_difficult_keep_their_separate_child_bounds(self):
        # Source has a transparent seam; do not let inline text bridge different sprites.
        self.assertFalse(self.c[755:864,3004:3008,3].any())
        self.assertFalse(self.c[755:763,3008:3285,3].any())
        self.assertFalse(self.c[855:864,3008:3285,3].any())
        for x,y,X,Y,channel in [(2613,755,3004,864,1),(3008,763,3285,855,0)]:
            data=self.c[y:Y,x:X,:].astype('int16')
            green=(data[...,1]-data[...,0]>50)&(data[...,3]>128)
            red=(data[...,0]-data[...,1]>50)&(data[...,3]>128)
            self.assertTrue(green.any() if channel else red.any())
            self.assertFalse(red.any() if channel else green.any())

    def test_header_and_all_other_sprites_preserved(self):
        self.assertEqual(self.sh,self.ch)
        self.assertEqual(self.ph,self.ch)
        change=np.any(self.c!=self.p,axis=-1)
        for x,y,X,Y in CELLS.values():
            change[y:Y,x:X]=False
        self.assertFalse(change.any())

    def test_protected_regions_match_original(self):
        for x,y,X,Y in [(2780,2220,4020,2720),(0,2350,1500,2576),(2520,2650,3590,3080),
                        (2390,652,3390,752),(3200,379,3334,445),(3296,794,3630,867)]:
            self.assertTrue(np.array_equal(self.c[y:Y,x:X],self.s[y:Y,x:X]))

if __name__=='__main__':
    SRC,PRIOR,CANDIDATE=map(Path,sys.argv[1:4])
    unittest.main(argv=[sys.argv[0],'-v'])
