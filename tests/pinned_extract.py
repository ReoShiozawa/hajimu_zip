"""Stream byte-exact neutral 3MF/ZIP64 members; verify cancellation and atomic publish."""
from hashlib import sha256
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import warnings
import zipfile
from xml.etree import ElementTree as ET

runtime=Path(sys.argv[1]).resolve()
plugin=Path(__file__).resolve().parents[1]/'hajimu_zip.hjp'
def digest(data):return sha256(data).hexdigest()
def jp(s):return json.dumps(str(s),ensure_ascii=False)
with tempfile.TemporaryDirectory() as td:
    root=Path(td); script=root/'check.jp'
    def run(text):
        script.write_text('取り込む '+jp(plugin)+' として Z\n'+text,encoding='utf8')
        p=subprocess.run([runtime,script],cwd=root,encoding='utf8',capture_output=True,timeout=45)
        assert p.returncode==0,(p.stderr,p.stdout)
        return [json.loads(l) for l in p.stdout.splitlines()]
    ns='http://schemas.microsoft.com/3dmanufacturing/core/2015/02'
    vertices=[(0,0,0),(1,0,0),(0,1,0),(0,0,1)]
    faces=[(0,2,1),(0,1,3),(0,3,2),(1,2,3)]
    mesh='<mesh><vertices>'+''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x,y,z in vertices)+'</vertices><triangles>'+''.join(f'<triangle v1="{i}" v2="{j}" v3="{k}"/>' for i,j,k in faces)+'</triangles></mesh>'
    model=f'<model unit="millimeter" xml:lang="en-US" xmlns="{ns}"><resources><object id="1" type="model">{mesh}</object></resources><build><item objectid="1"/></build></model>'.encode()
    rel=b'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="r1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel" Target="/3D/3dmodel.model"/></Relationships>'
    types=b'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>'
    def make(name,entries,compression=zipfile.ZIP_DEFLATED):
        with zipfile.ZipFile(root/name,'w',compression) as z,warnings.catch_warnings():
            warnings.simplefilter('ignore',UserWarning)
            for k,v in entries:
                with z.open(k,'w',force_zip64=True) as f:f.write(v)
    make('tetra.3mf',[('[Content_Types].xml',types),('_rels/.rels',rel),('3D/3dmodel.model',model)])
    rng=random.Random(20270102)
    data=bytes(rng.randrange(256) for _ in range(1024))*3072+bytes(range(19))
    n=len(data)
    make('files.zip',[('empty',b''),('pages/chunk.bin',data),('last.txt',b'tail')])
    def start(z,k,path,pin,total=n+500,count=20,ratio=1000):
        return f'Z["pinned_extract_begin"]({jp(z)},{jp(k)},{jp(path)},{jp(pin)},{total},{count},{ratio})'
    def exhaust(b,prefix=''):
        return run('var h='+b+'\nif h==null then\n    throw Z["エラー"]()\nend\n'+prefix+'''
var ticks=0
var prev=0
var v=null
while true:
    v=Z["pinned_extract_step"](h)
    if v==null then
        break
    end
    if v[2]<prev or v[2]-prev>65536 then
        throw "step budget"
    end
    prev=v[2]
    ticks+=1
    if v[0] then
        break
    end
end
print(json_encode([ticks,v,Z["pinned_extract_cancel"](h)]))
''')[0]
    def finish(z,k,path,data):
        ticks,r,closed=exhaust(start(z,k,path,digest(data)))
        assert closed is None and r is not None and r[0] and r[3]==len(data) and r[4]==digest(data),(ticks,r)
        assert (root/path).read_bytes()==data
        return ticks
    assert finish('files.zip','pages/chunk.bin','success.bin',data)>=n//65536
    finish('files.zip','empty','empty.out',b'')
    finish('tetra.3mf','3D/3dmodel.model','restored.model',model)
    tree=ET.parse(root/'restored.model')
    assert len(tree.findall(f'.//{{{ns}}}triangle'))==4 and len(tree.findall(f'.//{{{ns}}}vertex'))==4
    # Cancel after several actual reads. The requested name must never appear.
    b=start('files.zip','pages/chunk.bin','cancel.bin',digest(data))
    got=run('var h='+b+'\nfor i in range(5):\n    Z["pinned_extract_step"](h)\nend\nprint(json_encode([Z["pinned_extract_cancel"](h),Z["pinned_extract_step"](h)]))')
    assert got==[[True,None]] and not (root/'cancel.bin').exists()
    assert exhaust(start('files.zip','pages/chunk.bin','mismatch.bin','0'*64))[1] is None
    assert not (root/'mismatch.bin').exists()
    assert exhaust(start('files.zip','pages/chunk.bin','race.bin',digest(data)),'write_file("race.bin","keep")\n')[1] is None
    assert (root/'race.bin').read_bytes()==b'keep'
    for kw in [dict(total=999),dict(count=2),dict(ratio=1)]:
        assert run('print(json_encode('+start('files.zip','pages/chunk.bin','refused',digest(data),**kw)+'))')==[None]
    make('duplicates.zip',[('normal',b'first'),('NORMAL',b'second')])
    assert run('print(json_encode('+start('duplicates.zip','normal','refused',digest(b'first'))+'))')==[None]
    # Ordinary storage damage in the later member invalidates the earlier one too.
    make('late.zip',[('chosen',b'YES'),('later',b'this payload was good')],zipfile.ZIP_STORED)
    arc=(root/'late.zip').read_bytes();(root/'late.zip').write_bytes(arc.replace(b'payload was good',b'payload not good',1))
    assert exhaust(start('late.zip','chosen','partial',digest(b'YES')))[1] is None
    assert not (root/'partial').exists() and not list(root.glob('.hjp-*'))
    if len(sys.argv)>2:
        folder=Path(sys.argv[2]); h=(folder/'parts.model.json').read_bytes(); step=(folder/'block.step').read_bytes()
        make('cad.zip',[('part.step',step),('parts.model.json',h)])
        finish('cad.zip','part.step','r.step',step);finish('cad.zip','parts.model.json','r.model.json',h)
        assert b'ISO-10303-21;' in step and len(json.loads(h)['occurrences'])==2
        print('PASS SHA-exact neutral native CAD STEP and model-package snapshot')
        # The public model-package format above is NOT the desktop HJM file format.
        # A caller may provide a freshly generated neutral desktop file separately.
        app_file=folder/'modeler.hjm'
        if app_file.is_file():
            native=app_file.read_bytes()
            make('desktop.zip',[('modeler.hjm',native)])
            finish('desktop.zip','modeler.hjm','roundtrip.hjm',native)
            print('PASS SHA-exact separate caller-provided desktop HJM archive member')

print('PASS independent 3MF, ZIP64 local entry, CRC, total/ratio/count, >3MiB/64KiB, cancellation, wrong digest, no overwrite, no partial')
