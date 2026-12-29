"""CI-only packaging. No script runtime or toolchain is shipped to players."""
import argparse, hashlib, json, os, re, subprocess as sp, sys, tempfile, zipfile
from pathlib import Path
HERE=Path(__file__).resolve().parent
REPO=HERE.parents[1]
sys.path.insert(0,str(REPO/'tools/ferrari16'))
from pe_image_contract import assert_pe_image

GAME='OR2006C2C.exe'
DLL='dinput8.dll'
HOST='outrun-vr-host.exe'
MANAGER='00-AC-MANAGER.exe'
RETAIL='68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3'
# QA.json from the exact delivered ZIPs; unlike ACCEPTED these may *only*
# migrate with their matching receipt and an independently approved backup.
PREVIOUS=[
    # ed3effdbaba2f26c60648e32c6cca6dd80b52b533e4593b0fe4358c5410f81e4
    ('a8c3867acaf87360d7e244a6cabd230438396aed',
     'fa7b6f36b35a75f356b8660ff400c61344dc0a3a0cdc569effa3d66471c2b361',
     'd27b479e370c6c4f0a2208a784369c6d12fa65d2bf21141d666afea7be21c571'),
    # ce1dac0c5172016494b54bca0b46a62adcf48d7d4605519fd50cc3993ba77d27
    ('cd52cd81bae1bacd6a7343d7668d44df63547691',
     'aeb16340c8fcbd8a56045e5ce2f74ba8e2f4a672f1a67ff00359f6ca2dfea43e',
     '5be3f225810cb9da01fb2a56682405f0619a7bef5dce334f61f084656ee922f4'),
    # 2b93fd4077e88661a16eb31a2bdcf28cf37123d5898766c10fd1e79cfedaa772
    ('22233dda930f93e3af0db7a39fd659779202dbc0',
     '91f65020fab3528de73e335ade54d93b7343bf4aa9ad991f01619fe0cabf63b5',
     '205145cd08088c6f36459ebc48bb4e0df0e9e51e78537fb0144b31d51b1b1f2f'),
    # 15952cc1ef32daf2a5e74d4c831e216e97c5d0cf9e5e1f2cd8169cd79bf171d6
    ('f8f8481174a7db686578b5fe30b4392fe3a6cd1c',
     '9e5ae55bdfe44669f6ee3f12357f9da0661cddaac8c237e9cb4ed8ab45d6ed47',
     '39ba98d7324a7686443b1ed54cc43b26fac91a56983188812c3b38be5eced761'),
    # e7b939d5d7062966b1bdbba1b8ef72655daa015cd7492ffb9bf48cdca32652c7
    ('505e741da50babe30b6d39813ac5a7e55ebb5c3e',
     '27b26b560ed8118542eeda31fba01e384f2888dcd689dc4c507089234f7fdd7f',
     '2f0b96429a6586b3e6a9f1ddd53388c5e66e2de37039085dd90d7175a422a290'),
    # Windows job 151472684905
    ('c5778e9baee91b6f3ee9a2ce3d649bad86292807',
     '0b51ad215acf62fc13e38d3010c8ec5417f7e407f6ce2ece647d763a2e2c05ff',
     '5372f4e2deb714fef27213aa5b453e295c152cac7efd41edd2d975ae596539df'),
    # Windows run 49302516560
    ('e3722722a4a7c7cb49d2b69b790ec92691f46d5b',
     '4907c61da066cf928d3aa3dc73e6bfa2a4220faf05c5333ac1d223c25c6b1531',
     '85332ed09c2954c0ae9feeddbecfb1083e0d3937e387b50e53f4f1ea3881968b'),
    # Windows job 152965743607 (first 036ac7a build)
    ('036ac7ad7e6cc774165fda480c323a4c53f342dc',
     'd004896492b1df1ba7e187291be41bb622551181399ce32c57732573dabea127',
     '39bdd0c57cc8d980cb4458b47b833457d8b5a18c92e780cee3cabe5baa626c78'),
    # Windows job 160109071388 (rebuilt 036ac7a)
    ('036ac7ad7e6cc774165fda480c323a4c53f342dc',
     '16a61d17254e080e29506735b45ef89acb2f0c4fb08437bdf3a6e1ebec3a337a',
     '0d8a4a05232b542e410d0cff4a1eec9ff8af23e00b884fdf00adc45c40166315'),
    # Windows job 160122189809
    ('204d29b303f827a0f50814e93ba20221881eece4',
     '38c888c1b098854a19f85ae968ef88cd8ddd4a19ab5fe607c8e0e4bca611341a',
     '20737366c900502bb1b01ccb222b4ba893b242edf9f652a7b88ef1e6365e9d36'),
    # Windows run 51798305385 artifact 17853478105
    ('690568edd51df04da08ca0e40be7e6f1ec41fb53',
     '849ae22dce6004c423d1d685004fe107853b1e69f7aafac50d9b4dce4a4aa70d',
     'f25f9efba553ed9ed37ae194be8cd485f60d148c3e247f47c19f6c494464bb0e'),
    # Verified shipped ZIP QA.json, full ZIP and all entries validated.
    # eed040065fef85cfa2f402642af18571190d264502d893b50859ba86056763eb
    ('3774535cd1b6cb3701ac5ac6c818f1bd678927f6',
     '5edbf645a66b77f248443f921a72c845fd5df59f2c11b303417cbcdd62aa639f',
     'df88d3dfdf9310c0dc6270ade55fca60e8081a0d4b23d638acfb881bbb2f7b33'),
    # Shipped Windows package run 52541597249 artifact 18155045429.
    # 860b95523fede1d7a215543ed49e652208262fcf0df95812d14739c517d138da
    ('9a93d9e39154e26169918e185f24b7edbe5bc4e5',
     'a710cf673f3da0de192e0907c749a939d3f20eb122c1a9707cda14a5f9b403a3',
     'f55252148cf0d8a0dd9e4942e9ff8b81dae67c331b88c9be429b577de676a07b'),
    # Verified shipped Windows package (run 52547207580, artifact 18156232934).
    # 238198ee4dc840058c15f66431032ddd541d810c0057eed936723ed7f76654a2
    ('a0576280a5e3f9ea308daa846d5fe41b1766efb0',
     '157986a6ae4ddf6ddf959a41da887beef027501dceeee1dbc2ddfb89e545471a',
     '59ef202c42db0c60fc586835f514889e3f27aa7b733894ab6df39d312509d2c6')]
ACCEPTED=[
    # v0.03 unmodified
    ('5d3c4fa550f3589323d1bddf65f475915f97b1bcdd3904ba50df865e002b7443',
     '8c7e574214eb39a11db906e97465da77e69402bc7aeaeb835bc8e732ad3d661f'),
    # general 9ec10a8
    ('4eabbf0e20e959e8cf2eeb5c67525afdd734a89241cb7ca837ac508e6d3510eb',
     '73848000bc537d7a1e4b657022d8353bebfc00c22582bbb2445529e7415ae6a5'),
    # AC 07276ab as installed by Direct v2
    ('fc25f0dc4b11f3643cc4eee14e8e6da054ed783777d16b7e3ea1e9c18ef373f7',
     '7c63eb788bc5c5cfb8d206bcfa7a007628bb80a4a0ce7e49b7343a57be82437b')]
def digest(data): return hashlib.sha256(data).hexdigest()

def build(a):
    if not re.fullmatch('[0-9a-f]{40}',a.sha): raise ValueError('expected exact commit SHA')
    bits=[a.dll.read_bytes(),a.host.read_bytes()]
    if not all(0<len(b)<=128*1024**2 for b in bits): raise ValueError('bad payload size')
    retail=RETAIL
    approved=ACCEPTED
    previous=PREVIOUS
    if a.fixture:
        previous=[(PREVIOUS[0][0],digest(b'previous fixture dll'),digest(b'previous fixture host')),
                  (PREVIOUS[1][0],digest(b'large fixture dll'),digest(b'large fixture host')),
                  (PREVIOUS[2][0],digest(b'physical fixture dll'),digest(b'physical fixture host')),
                  (PREVIOUS[3][0],digest(b'visual fixture dll'),digest(b'visual fixture host')),
                  (PREVIOUS[4][0],digest(b'scene fixture dll'),digest(b'scene fixture host'))]
        for release,label in zip(PREVIOUS[5:],('provenance','needle','first-036','rebuilt-036','receipt-204d','receipt-690568e','receipt-3774535','receipt-9a93d9e','receipt-a057628'),strict=True):
            previous.append((release[0],digest((label+' fixture dll').encode()),
                             digest((label+' fixture host').encode())))
        retail=digest((a.fixture/GAME).read_bytes())
        if retail==RETAIL: raise ValueError('never use a retail EXE as a fixture')
        approved=[tuple(digest((a.fixture/n).read_bytes()) for n in (DLL,HOST))]
        if a.zip: raise ValueError('test doubles must not be packaged')
    else:
        assert_pe_image(bits[0],0x14c,True,'runtime DLL')
        assert_pe_image(bits[1],0x8664,False,'runtime host')
        if os.getenv('GITHUB_SHA') and a.sha!=os.environ['GITHUB_SHA']:
            raise ValueError('production SHA must match the building workflow')
    a.out.mkdir(parents=True,exist_ok=True)
    pins='''internal static class Build {
    internal const string Game = "%s", Source = "%s", Banner = "%s";
    internal static readonly string[] Pair = {"%s","%s"};
    internal sealed class Release {
        internal readonly string Source;
        internal readonly string[] Pair;
        internal Release(string source,string dll,string host){Source=source;Pair=new[]{dll,host};}
    }
    internal static readonly Release[] Previous = {
%s
    };
    internal static readonly string[][] Allowed = {
%s
    };
}
'''%(retail,a.sha,'FIXTURE / ' if a.fixture else '',digest(bits[0]),digest(bits[1]),
     ',\n'.join('      new Release("%s","%s","%s")'%r for r in previous),
     ',\n'.join('      new string[]{"%s","%s"}'%p for p in approved))
    csc=Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    with tempfile.TemporaryDirectory() as d:
        tmp=Path(d)
        for n,b in zip((DLL,HOST),bits): (tmp/n).write_bytes(b)
        (tmp/'Build.cs').write_text(pins,encoding='utf8')
        exe=tmp/MANAGER
        sp.check_call([csc,'/nologo','/codepage:65001','/target:winexe','/platform:x64','/optimize+',
                       '/r:System.dll','/r:System.Core.dll','/r:System.Drawing.dll','/r:System.Windows.Forms.dll',
                       '/warn:4','/warnaserror+','/resource:'+DLL+',payload0,private',
                       '/resource:'+HOST+',payload1,private','/out:'+MANAGER,
                       str(HERE/'Manager.cs'),'Build.cs'],cwd=tmp,timeout=70)
        binary=exe.read_bytes()
    # Managed x64 PE may have zero AddressOfEntryPoint; its entry is a CLR token.
    import struct
    pe=struct.unpack_from('<I',binary,60)[0]
    if binary[:2]!=b'MZ' or binary[pe:pe+6]!=b'PE\x00\x00\x64\x86' or not struct.unpack_from('<I',binary,pe+24+112+14*8)[0]:
        raise ValueError('not an x64 managed application')
    dest=a.out/MANAGER
    if dest.exists(): raise FileExistsError(dest)
    dest.write_bytes(binary)
    print('TEST_ONLY' if a.fixture else 'DISTRIBUTION',a.sha,MANAGER,digest(binary),len(binary),flush=True)
    if a.fixture: return
    files={MANAGER:binary,'AC-Portable/docs/START_KO.txt':(HERE/'START_KO.txt').read_text(encoding='utf-8').replace('\n','\r\n').encode('utf-8-sig')}
    for license_name in ['COPYING.GPL3','THIRD_PARTY_NOTICES.md','LICENSE.md']:
        files['AC-Portable/docs/'+license_name]=(REPO/license_name).read_bytes()
    full=a.dll.parent/'LICENSES.txt'
    if full.is_file(): files['AC-Portable/docs/LICENSES.txt']=full.read_bytes()
    record={'Schema':1,'BuildSourceSha':a.sha,'Source':'https://github.com/thp32tt/OutRun2006Tweaks/tree/'+a.sha,
            'EntryPoint':MANAGER,'PayloadSha256':{k:digest(v) for k,v in zip([DLL,HOST],bits)},
            'ContentSha256':{k:digest(v) for k,v in files.items()},
            'ThirdPartyModelsBundled':False,'RuntimeValidation':'UNTESTED','TestFixture':False}
    files['AC-Portable/docs/QA.json']=(json.dumps(record,indent=2,sort_keys=True)+'\n').encode('ascii')
    for n,b in files.items():
        if n!=MANAGER:
            p=a.out/n
            p.parent.mkdir(parents=True,exist_ok=True)
            with p.open('xb') as fp: fp.write(b)
    if a.zip:
        a.zip.parent.mkdir(parents=True,exist_ok=True)
        with zipfile.ZipFile(a.zip,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
            for name,data in files.items(): z.writestr(name,data)
        with zipfile.ZipFile(a.zip) as z:
            if z.testzip() or set(z.namelist())!=set(files) or any(z.read(n)!=b for n,b in files.items()):
                raise ValueError('zip readback error')
        print('AC_PACKAGE_CRC_PASS',digest(a.zip.read_bytes()),a.zip)
    print(json.dumps(record,sort_keys=True))

if __name__=='__main__':
    p=argparse.ArgumentParser()
    for name in ['dll','host','out','fixture','zip']:
        p.add_argument('--'+name,type=Path,required=name in ('dll','host','out'))
    p.add_argument('--sha',required=True)
    build(p.parse_args())
