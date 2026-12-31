"""厳格なZIP metadata/全CRC検査をPythonの独立生成と実APIで検証する。"""
from pathlib import Path
import io
import struct
import subprocess
import sys
import tempfile
import warnings
import zipfile

runtime=Path(sys.argv[1]).resolve()
plugin=Path(__file__).resolve().parents[1]/"hajimu_zip.hjp"
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    p=root/"verify.jp"
    def run(src):
        p.write_text(f'取り込む "{plugin}" として Z\n'+src,encoding="utf8")
        r=subprocess.run([runtime,p],cwd=root,check=True,capture_output=True,text=True,timeout=20)
        return r.stdout.splitlines()
    def verify(name,budget=1000000,entries=1000,ratio=10000):
        return run(f'print(Z["全体検証"]("{name}",{budget},{entries},{ratio}))\nprint(Z["エラー"]())')
    with zipfile.ZipFile(root/"good.zip","w",zipfile.ZIP_DEFLATED) as z:
        z.writestr("図/","")
        with z.open("図/item.bin","w",force_zip64=True) as f:f.write(bytes(range(256))*40)
        z.writestr("empty","")
    assert verify("good.zip")==["[3, 10240]",""],verify("good.zip")
    (root/"source").mkdir()
    (root/"source"/"図.bin").write_bytes(bytes(range(256))*4)
    assert run('print(Z["pack_dir"]("from-plugin.zip","source",6))')==["真"]
    assert verify("from-plugin.zip")==["[1, 1024]",""],verify("from-plugin.zip")
    # seekできない出力でPythonが実際にdata descriptorを書き出す。
    class NonSeek(io.BytesIO):
        def seekable(self):return False
        def seek(self,*args):raise OSError("nonseekable")
    output=NonSeek()
    with zipfile.ZipFile(output,"w",zipfile.ZIP_DEFLATED) as z:
        with z.open("a","w",force_zip64=True) as handle:handle.write(b"abc"*400)
    (root/"descriptor.zip").write_bytes(output.getvalue())
    assert verify("descriptor.zip")==["[1, 1200]",""],verify("descriptor.zip")
    # ZIP64 EOCDも独立に生成（閾値だけ低くし、実データを4GiBに膨らませない）
    old=zipfile.ZIP64_LIMIT
    try:
        zipfile.ZIP64_LIMIT=100
        with zipfile.ZipFile(root/"zip64.zip","w",zipfile.ZIP_STORED) as z:z.writestr("big",bytes(range(256)))
    finally:zipfile.ZIP64_LIMIT=old
    assert verify("zip64.zip")==["[1, 256]",""],verify("zip64.zip")
    for kwargs in [{"budget":10239},{"entries":2},{"ratio":1}]:
        assert verify("good.zip",**kwargs)[0]=="null"
    data=(root/"good.zip").read_bytes()
    def corrupt(name,buf):
        (root/name).write_bytes(buf)
        r=verify(name)
        assert r[0]=="null" and r[1],(name,r)
    central=data.index(b"PK\x01\x02")
    a=bytearray(data);a[central+46]=ord("x");corrupt("name.zip",a)
    a=bytearray(data);a[central+10]=0;corrupt("method.zip",a)
    a=bytearray(data);a[central+42:central+46]=struct.pack("<I",1);corrupt("offset.zip",a)
    corrupt("trunc.zip",data[:-1])
    with zipfile.ZipFile(root/"plain.zip","w",zipfile.ZIP_STORED) as z:z.writestr("sample","payload")
    corrupt("crc.zip",(root/"plain.zip").read_bytes().replace(b"payload",b"payloae",1))
    desc=output.getvalue();i=desc.index(b"PK\x07\x08");a=bytearray(desc);a[i+4]^=1;corrupt("descriptor-bad.zip",a)
    for names in [("a","a"),("a","A"),("a","a/b"),("safe","../escape"),("CON.txt","other")]:
        with zipfile.ZipFile(root/"bad.zip","w") as z,warnings.catch_warnings():
            warnings.simplefilter("ignore",UserWarning)
            for name in names:z.writestr(name,"x")
        assert verify("bad.zip")[0]=="null",names
    with zipfile.ZipFile(root/"link.zip","w") as z:
        info=zipfile.ZipInfo("link");info.create_system=3;info.external_attr=(0o120777<<16)
        z.writestr(info,"target")
    assert verify("link.zip")[0]=="null"
    assert not list(root.glob(".hjp-*")) and not(root/"escape").exists()
print("PASS strict ZIP central/local, ZIP64 EOCD/local/descriptor, CRC, bounds, path/link checks, plugin-generated ZIP")
