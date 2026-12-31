"""実際のHajimuランタイムから呼び、Python標準zipfile/zlibと照合する。"""
import subprocess
import sys
import tempfile
import warnings
import zipfile
import zlib
from pathlib import Path

runtime = Path(sys.argv[1]).resolve()
plugin = Path(__file__).resolve().parents[1] / "hajimu_zip.hjp"

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)

    def run(body):
        script = root / "run.jp"
        script.write_text(f'取り込む "{plugin}" として P\n' + body, encoding="utf8")
        proc = subprocess.run([runtime, script], cwd=root, check=False, timeout=20,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        assert proc.returncode == 0, proc.stderr + proc.stdout
        return proc.stdout.splitlines()

    payload = bytes(range(256)) * 43
    with zipfile.ZipFile(root / "fixture.zip", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("start", "ignore")
        with z.open("図/geometry.bin", "w", force_zip64=True) as item:
            item.write(payload)
        z.writestr("empty", b"")
    results = run(f'''var h = P["バイト読込開始"]("fixture.zip","図/geometry.bin",{len(payload)})
var is_done = 偽
while is_done == 偽:
    var block_result = P["binary_read"](h,317)
    is_done = block_result[0]
    print(block_result[1])
    if is_done:
        print(block_result[2] == {zlib.crc32(payload)})
    end
end
print(P["バイト読込中断"](h))
''')
    import json
    assert results[-2:] == ["真", "null"], results[-2:]
    chunks = [json.loads(line) for line in results[:-2]]
    assert chunks[-1] == [] and all(len(c) <= 317 for c in chunks)
    assert bytes(b for chunk in chunks for b in chunk) == payload
    assert run('''var h = P["binary_open"]("fixture.zip","empty",0)
print(P["バイト読込続行"](h,8192))
var n = P["binary_open"]("fixture.zip","empty",0)
print(P["binary_cancel"](n))
print(P["binary_read"](n,5))
print(P["binary_open"]("fixture.zip","図/geometry.bin",3))
print(P["binary_open"]("fixture.zip","missing",3))
var m = P["binary_open"]("fixture.zip","empty",0)
print(P["binary_read"](m,8193))
print(P["binary_read"](m,8))
''') == ["[真, [], 0]", "真", "null", "null", "null", "null", "null"]
    assert run('''print(P["バイト書込"]("out.zip","日本語.bin",[0,128,255,0]))
print(P["write_bytes"]("out.zip","new",[]))
print(P["write_bytes"]("bad.zip","new",[256]))
''') == ["真", "null", "null"]
    with zipfile.ZipFile(root / "out.zip") as z:
        assert z.read("日本語.bin") == bytes([0,128,255,0])
        assert z.testzip() is None
    assert not (root / "bad.zip").exists()
    with zipfile.ZipFile(root / "dupe.zip","w") as z, warnings.catch_warnings():
        warnings.simplefilter("ignore", UserWarning)
        z.writestr("x", "")
        z.writestr("x", "")
    assert run('var h = P["binary_open"]("dupe.zip","x",0)\nprint(P["binary_read"](h,8))') == ["null"]
    # 通信時の一部破損を模した通常の短いテキストデータ。終端前の読込失敗は確定扱いしない。
    with zipfile.ZipFile(root / "broken.zip","w", zipfile.ZIP_STORED) as z:
        z.writestr("sample", b"sample_payload")
    broken = root / "broken.zip"
    broken.write_bytes(broken.read_bytes().replace(b"sample_payload", b"sample_payloae", 1))
    result = run('''var h = P["binary_open"]("broken.zip","sample",100)
var first = P["binary_read"](h,64)
if first == null:
    print("rejected")
else:
    print(P["binary_read"](h,64))
end''')
    assert result in (["rejected"], ["null"]), result
print("PASS binary entry chunks, CRC, limits, cancel, duplication, atomic writes and ZIP64-local-header fixture")
