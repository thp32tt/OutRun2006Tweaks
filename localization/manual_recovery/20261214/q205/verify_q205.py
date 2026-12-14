"""Q205 base-only P0 acceptance check; reads stored DDS rows independent of producer."""
from pathlib import Path
from hashlib import sha256
import json
import sys
import struct
import io
import zipfile

from PIL import Image


BASE = Path(__file__).resolve().parent
IN = BASE / 'inputs'
NAME = 'ACF61D7C_1024x512.dds'
SLOTS = (
    ('OPTIONS', (1591,1423,2316,1568), (1597,1429,1843,1562), 18084,
     'd34907bea19e287e83ac0068b8961ccd332f465ab307daae0dcd6f78904e192e'),
    ('RANKINGS', (33,1245,930,1388), (39,1251,271,1382), 18221,
     '500b2c0cb2fb2634b63cb6175c05ac5c789ef6439d32174881efb3afb2ecd37d'),
)

def digest(data):
    return sha256(data).hexdigest()

def check(path):
    task = json.loads((IN/'task.json').read_text())
    src, old, donor = ((IN/f'{n}.dds').read_bytes() for n in ('source','prior','B306'))
    assert digest(src) == task['source_dds_sha256'] == '58a75fe75b5672169dcc2ed1f9993d462d80b700d4e12dad453b70f2ab701a5f'
    assert digest(old) == task['candidate_dds_sha256'] == '0c5f93a8e56496203157f737a272431873cea8b75786fa85e982c69e331f6a4a'
    assert digest(donor) == 'd309c8b5243e901642e640eb3b9f3593e5c5b60981156ce11901f88ab8279b70'
    with zipfile.ZipFile(BASE.parent / 'C1/repair.zip') as z:
        report = z.read('qa_report.json')
        assert digest(report) == '73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
        assert json.loads(report)['tasks'][18] == task
        with zipfile.ZipFile(io.BytesIO(z.read('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip'))) as package:
            assert package.read(task['target']) == old
    out = path.read_bytes()
    assert len(out) == 33554560 and out[:128] == old[:128] == src[:128] == donor[:128]
    assert digest(out[:128]) == '8879e51b5ae7689d58b86a80001060eda7286fbfde07a03702b2f4cfa128df57'
    assert struct.unpack_from('<5I', out, 12) == (2048,4096,16384,1,1)
    assert struct.unpack_from('<8I',out,76) == (32,65,0,32,255,65280,16711680,4278190080)
    im = Image.open(path).convert('RGBA').transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    assert im.size == (4096,2048)
    errors = []
    expected = bytearray(old)
    for name, box, expected_ink, count, ref in SLOTS:
        x,y,r,b = box
        for row in range(2048-b,2048-y):
            i = 128+row*16384+4*x
            j = 128+row*16384+4*r
            expected[i:j] = donor[i:j]
        cell = im.crop(box)
        a = cell.getchannel('A')
        l,t,w,h = a.getbbox()
        extent = (x+l,y+t,x+w,y+h)
        n = (r-x)*(b-y)-a.histogram()[0]
        red = sum(1 for p in cell.getdata() if p[3] and p[:3] == (186,0,0))
        exact = digest(cell.tobytes()) == ref
        passed = exact and extent == expected_ink and red == n == count
        print(name,'PASS' if passed else 'FAIL',dict(ink=extent,pixels=n,red=red,donor_cell_exact=exact))
        if not passed:
            errors.append(name)
    if out != expected:
        errors.append('DDS must equal prior with exactly two B306 source boxes')
    prev = Image.open(IN/'prior.dds').convert('RGBA').transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    protected = [x['roi'] for x in task['painted'] if x['roi_id']!='Q205_0e3ad8edf0bfe64d_RB_B']
    assert len(protected)==15
    protected += [x['bbox_xyxy'] for x in task['holds']]
    protected += [(3409,1978,3779,2038),(33,1388,930,1389)]
    for roi in protected:
        assert prev.crop(roi).tobytes() == im.crop(roi).tobytes(), roi
    guard = [c for c in im.crop((33,1388,930,1389)).getdata() if c[3]]
    assert len(guard) == 32 and all(c[:3] == (0,0,0) for c in guard)
    print('15 previous translations, 4 HOLD records, small RANKINGS, 32 adjacent black pixels: byte-exact')
    if errors:
        print('REJECT:',errors)
        return 1
    print('TEST_ONLY P0 static verification PASS',digest(out),'runtime UNTESTED; OPEN_USER_INGAME_FAIL')
    return 0

if __name__ == '__main__':
    sys.exit(check(Path(sys.argv[1]) if len(sys.argv)>1 else BASE/'candidate'/NAME))
