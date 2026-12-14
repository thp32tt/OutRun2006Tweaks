"""Native DDS regression checks for the two damaged 45530926148 Q188 rows."""
import hashlib
import os
from pathlib import Path
import struct
import unittest
import numpy as np

FILE_VARS=('Q188_SOURCE','Q188_BASE','Q188_DDS')
SRC,BASE,SUBJECT=(Path(os.environ.get(name,'')) for name in FILE_VARS)
TWO_ROWS=((6,1259,1727,1325),(4,1901,1720,1969))

def read(p):
    data=p.read_bytes()
    return data[:128],np.frombuffer(data,dtype=np.uint8,offset=128).reshape(2048,2048,4)[::-1]

@unittest.skipUnless(all(os.environ.get(name) for name in FILE_VARS), 'requires exact HD fixtures and recovered Q188 DDS')
class Q188Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sh,cls.src=read(SRC)
        cls.bh,cls.prev=read(BASE)
        cls.gh,cls.got=read(SUBJECT)

    def test_source_and_failure_fixture(self):
        self.assertEqual(hashlib.sha256(SRC.read_bytes()).hexdigest(),'dfc72a0d66c30257066d56c2b325dca00832ceeda0d07d46443c27b396e0cb38')
        self.assertEqual(hashlib.sha256(BASE.read_bytes()).hexdigest(),'bc48d3eee80a0b5761fd8b9389ab97688c323859706f4c4d62687412985f490a')
        self.assertEqual(int((self.prev[1259:1325,7:279,3]>=16).sum()),7224)
        self.assertEqual(int((self.prev[1259:1325,6:279,3]>0).sum()),7406)

    def test_english_prefix_absent_including_soft_fringes(self):
        self.assertFalse(self.got[1259:1325,:285,3].any())

    def test_ghost_car_one_line_at_native_scale(self):
        # The two-line regression has a blank central horizontal band inside
        # the opaque strokes at y=1935. Use 128, not just the antialiased halo.
        row=self.got[1901:1969,:,3] >= 128
        rows=np.where(row.any(axis=1))[0]
        self.assertGreaterEqual(len(rows),54)
        self.assertTrue(np.all(np.diff(rows)==1))
        # The newly laid-out rows must not touch each other.
        empty=~self.got[1901:1969,750:875,3].any(axis=0)
        self.assertIn('1'*14,''.join('1' if x else '0' for x in empty))

    def test_native_header_unchanged_and_only_two_cells_written(self):
        self.assertEqual(self.gh,self.sh)
        self.assertEqual(self.sh,self.bh)
        self.assertEqual(struct.unpack_from('<II',self.gh,12),(2048,2048))
        self.assertEqual(struct.unpack_from('<I',self.gh,28)[0],1)
        outside=np.any(self.got!=self.prev,axis=2)
        for x,y,X,Y in TWO_ROWS:
            outside[y:Y,x:X]=False
        self.assertFalse(outside.any())

    def test_original_protected_pixels(self):
        for x,y,X,Y in TWO_ROWS:
            src=self.src[y:Y,x:X,:]
            output=self.got[y:Y,x:X,:]
            still_clear=(output[:,:,3]==0)&(src[:,:,3]==0)
            self.assertTrue(np.array_equal(src[still_clear],output[still_clear]))
            self.assertTrue(np.all(output[(src[:,:,3]>0)&(output[:,:,3]==0)]==0))

if __name__=='__main__':
    if not all(os.environ.get(name) for name in FILE_VARS):
        raise SystemExit('Set Q188_SOURCE, Q188_BASE, Q188_DDS to the three fixture files.')
    unittest.main()
