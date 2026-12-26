"""公開するプラグインを実際のはじむで検証する。"""
import os, pathlib, subprocess, sys, tempfile, zipfile, csv
import xml.etree.ElementTree as ET

pkg=sys.argv[1]
exe=pathlib.Path(sys.argv[2]).resolve()
base=pathlib.Path.cwd()
src=base/pkg if (base/pkg/"example.jp").exists() else base
with tempfile.TemporaryDirectory() as tmp:
    d=pathlib.Path(tmp)
    payload=bytes(range(256))*4096
    (d/"input.bin").write_bytes(payload)
    (d/"data.csv").write_bytes('id,label\r\n2,"a,b"\r\n1,"日\n本"\r\n'.encode())
    (d/"bad.csv").write_bytes(b'a,b\n"oops')
    code=(src/"example.jp").read_text(encoding="utf-8")
    file=d/"run.jp"
    file.write_text(code.replace("./hajimu_",base.as_posix()+"/hajimu_"),encoding="utf-8")
    r=subprocess.run([exe,file],cwd=d,timeout=90,capture_output=True,encoding="utf-8")
    expected=(src/"expected.txt").read_text(encoding="utf-8").splitlines()
    if r.returncode or r.stdout.splitlines()!=expected:
        raise RuntimeError((r.returncode,r.stdout[:600],r.stderr[:900],expected))
    if pkg=="zip":
        jp_name="資料/集計.txt"
        code=file.read_text(encoding="utf-8").splitlines()[0]
        with zipfile.ZipFile(d/"from-python.zip","w") as fixture:
            fixture.writestr(jp_name,"OK".encode())
        file.write_text(code+'\n'+f'表示(P["write_text"]("unicode.zip","{jp_name}","日本語"))\n'
                        +f'表示(P["list"]("from-python.zip")[0]=="{jp_name}")\n'
                        +f'表示(P["read_text"]("from-python.zip","{jp_name}"))\n',encoding="utf-8")
        result=subprocess.run([exe,file],cwd=d,env=dict(os.environ,LC_ALL="C",LANG="C"),
                              capture_output=True,text=True,encoding="utf-8",timeout=10)
        assert result.returncode==0 and result.stdout.splitlines()==["真","真","OK"],result
        with zipfile.ZipFile(d/"unicode.zip") as external:
            assert external.getinfo(jp_name).flag_bits & 0x800
            assert external.read(jp_name).decode()=="日本語"
        assert (d/"copy.bin").read_bytes()==payload
        with zipfile.ZipFile(d/"a.zip") as z:
            assert z.read("sub/file.bin")==payload and z.testzip() is None
    if pkg=="test":
        root=ET.parse(d/"result.xml").getroot()
        assert root.get("failures")=="1" and len(root.findall("testcase"))==5
    if pkg=="dataframe":
        with (d/"out.csv").open(encoding="utf-8",newline="") as f:
            assert list(csv.reader(f))==[["id","label"],["2","a,b"],["1","日\n本"]]
    if pkg=="plot":
        for file in ["bar","line","scatter","hist","series"]:
            assert ET.parse(d/(file+".svg")).getroot().tag.endswith("}svg")
        assert "A &amp; B" in (d/"series.svg").read_text(encoding="utf-8")
    assert not list(d.glob(".hjp-*"))
    print("PASS",pkg)
