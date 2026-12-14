"""Independent raw-on-disk tests for two strictly scoped manual localization repairs.
Use Python 3 + numpy + Pillow, no network. Calls also accept old DDS or full donor as negative controls.
"""
import argparse, hashlib, io, json, struct, zipfile
from pathlib import Path
import numpy as np
from PIL import Image

def sha(b):
    return hashlib.sha256(b).hexdigest()

def check(key, folder, path, archive):
    if not __debug__:
        raise RuntimeError('verifier requires assertions enabled')
    inputs=folder/'inputs'
    task=json.loads((inputs/'task.json').read_bytes())
    backup=(inputs/'prior.dds').read_bytes()
    if archive:
        with zipfile.ZipFile(archive) as z:
            report=z.read('qa_report.json')
            assert sha(report)=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
            assert json.loads(report)['tasks'][83 if key=='137' else 33]==task
            with zipfile.ZipFile(io.BytesIO(z.read('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip'))) as nested:
                assert nested.read(task['target'])==backup
    original=(inputs/'source.dds').read_bytes()
    assert sha(original)==task['source_dds_sha256']
    assert sha(backup)==task['candidate_dds_sha256']
    data=path.read_bytes()
    assert len(data)==len(original)==len(backup) and data[:128]==original[:128]==backup[:128]
    height,width,pitch,depth,mips=struct.unpack_from('<5I',data,12)
    assert pitch==width*4 and mips==1 and [width,height]==task['native_size']
    fmt='BGRA' if key=='137' else 'RGBA'
    def read(buf):
        return np.asarray(Image.frombytes('RGBA',(width,height),buf[128:],'raw',fmt,pitch,-1))
    src,prev,out=[read(z) for z in (original,backup,data)]
    edit=np.zeros((height,width),bool)
    if key=='137':
        # Independently derive the six source ink boxes from broad, non-touching bands.
        bands=[(0,48,980,138),(1190,70,1660,140),(0,140,640,224),(770,140,1560,224),(0,224,550,312),(810,224,1710,312)]
        expected=[(536,55,255),(176,26,170),(205,54,170),(207,54,170),(226,65,255),(349,65,255)]
        guards=[(0,312,2048,1024),(1778,50,2048,200)]
    else:
        bands=[(2020,230,2930,340)]
        expected=[(605,87,255)]
        guards=[(2000,332,3072,500),(2527,1237,3621,1532)]
    errors=[]
    for i,(x,y,r,b) in enumerate(bands):
        yy,xx=np.where(src[y:b,x:r,3]!=0)
        x1,x2=x+int(xx.min()),x+int(xx.max())+1
        y1,y2=y+int(yy.min()),y+int(yy.max())+1
        edit[y1:y2,x1:x2]=True
        cell=out[y1:y2,x1:x2]
        yy,xx=np.where(cell[...,3]!=0)
        if not yy.size:
            errors.append((i,'missing ink')); continue
        margins=[int(xx.min()),int(yy.min()),x2-x1-int(xx.max())-1,y2-y1-int(yy.max())-1]
        measured=(int(np.ptp(xx))+1,int(np.ptp(yy))+1,int(cell[...,3].max()))
        well_formed=measured==expected[i] and min(margins)>=3 and abs(margins[0]-margins[2])<=1 and abs(margins[1]-margins[3])<=1
        if key=='137' and np.any(cell[yy,xx,:3]!=255): well_formed=False
        if not well_formed:errors.append((i,'geometry, alpha, color'))
        print('source ink',x1,y1,x2,y2,'output WHA',measured,'margin LTRB',margins,'PASS' if well_formed else 'FAIL')
    diff=np.any(out!=prev,axis=2)
    if np.any(diff&~edit):errors.append(('outside',int(np.sum(diff&~edit))))
    # Only original ink, previous ink and actual new glyph coverage may differ.
    permitted=edit&((src[...,3]>0)|(prev[...,3]>0)|(out[...,3]>0))
    if np.any(diff&~permitted):errors.append(('uncovered',int(np.sum(diff&~permitted))))
    for x,y,r,b in guards:
        if np.any(diff[y:b,x:r]):errors.append(('protected',x,y,int(np.sum(diff[y:b,x:r]))))
    if key=='137' and not np.array_equal(src[312:],out[312:]):errors.append('carbon panel changed')
    if key=='060' and not np.array_equal(src[332:500,2000:3072],out[332:500,2000:3072]):errors.append('BEST TIME damaged')
    if errors:
        print('REJECT',errors);return 1
    # Inspect persisted PNG and DDS decoder independently from producer's row view.
    final=np.asarray(Image.open(path).convert('RGBA').transpose(Image.Transpose.FLIP_TOP_BOTTOM))
    assert np.array_equal(out,final)
    for name,pixels in [('source',src),('prior',prev),('final',out)]:
        assert np.array_equal(np.asarray(Image.open(path.parent/(name+'.png'))),pixels)
    clear=np.asarray(Image.open(path.parent/'clean.png'))
    assert np.array_equal(clear[~edit],src[~edit]) and not clear[...,3][edit].any()
    masks=path.parent/'masks'
    assert np.array_equal(np.asarray(Image.open(masks/'restrictions.png'))>0,edit)
    assert np.array_equal(np.asarray(Image.open(masks/'source_alpha.png')),np.where(edit,src[...,3],0))
    assert np.array_equal(np.asarray(Image.open(masks/'changes.png'))>0,diff)
    print('PASS persisted DDS + dual decoders + source/CLEAN/final + protected regions',
          'sha256',sha(data),'outside zero, protected count',int((~edit).sum()),'runtime UNTESTED')
    return 0

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('key',choices=['060','137'])
    p.add_argument('folder',type=Path)
    p.add_argument('--dds',type=Path)
    p.add_argument('--archive',type=Path)
    a=p.parse_args()
    fn=Path(json.loads((a.folder/'inputs/task.json').read_text())['target']).name
    raise SystemExit(check(a.key,a.folder,a.dds or a.folder/'candidate'/fn,a.archive))

