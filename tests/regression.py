"""一括展開の全件成功・失敗時の後始末を検証する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

binary = Path(sys.argv[1]).resolve()
plugin = Path(__file__).resolve().parents[1] / "hajimu_zip.hjp"
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    source = root / "素材"
    (source / "空").mkdir(parents=True)
    (source / "画像").mkdir()
    data = bytes(range(256)) * 300
    (source / "画像" / "a.bin").write_bytes(data)
    (source / "本文").write_bytes(b"abc")

    def invoke(expr, success):
        script = root / "run.jp"
        script.write_text(f'取り込む "{plugin.as_posix()}" として P\n表示(P{expr})\n表示(P["エラー"]())\n', encoding="utf-8")
        result = subprocess.run([binary, script], cwd=root, capture_output=True,
                                encoding="utf-8", timeout=20, check=True)
        lines = result.stdout.splitlines()
        if success:
            assert lines == ["真", ""], lines
        else:
            assert len(lines) == 2 and lines[0] == "null" and lines[1], lines
        assert not list(root.glob(".hjp-*"))

    invoke('["フォルダー圧縮"]("ok.zip","素材",9)', True)
    with zipfile.ZipFile(root / "ok.zip") as z:
        assert z.read("画像/a.bin") == data and "空/" in z.namelist()
    invoke('["一括展開"]("ok.zip","復元")', True)
    assert (root / "復元/空").is_dir()
    assert (root / "復元/画像/a.bin").read_bytes() == data
    invoke('["extract_all"]("ok.zip","復元")', False)
    assert (root / "復元/本文").read_bytes() == b"abc"
    invoke('["pack_dir"]("素材/self.zip","素材",0)', False)
    assert not (source / "self.zip").exists()
    invoke(f'["extract_limited"]("ok.zip","limited",{len(data)+2})', False)
    assert not (root / "limited").exists()
    invoke(f'["制限展開"]("ok.zip","limited",{len(data)+3})', True)
    for name in ["../escape", "a/../../escape", "CON.txt", "a:stream", "x/./y"]:
        with zipfile.ZipFile(root / "bad.zip", "w") as z:
            z.writestr("first", b"ok")
            z.writestr(name, b"reject")
        invoke('["extract_all"]("bad.zip","bad")', False)
        assert not (root / "bad").exists() and not (root / "escape").exists()
    with zipfile.ZipFile(root / "long.zip", "w") as z:
        z.writestr("large", bytes(2**21))
    script = root / "steps.jp"
    script.write_text(f'''取り込む "{plugin.as_posix()}" として P
var first = P["extract_begin"]("long.zip","cancelled",3000000)
表示(P["展開続行"](first)[0])
表示(P["extract_cancel"](first))
表示(P["extract_step"](first))
var second = P["展開開始"]("long.zip","complete",3000000)
var state = P["extract_step"](second)
while state[0] == 偽:
    state = P["extract_step"](second)
end
表示(state)
''', encoding="utf-8")
    r = subprocess.run([binary, script], cwd=root, capture_output=True, encoding="utf-8", timeout=20)
    assert r.returncode == 0 and r.stdout.splitlines() == ["偽","真","null","[真, 1, 2097152]"], r
    assert not (root / "cancelled").exists()
    assert (root / "complete/large").stat().st_size == 2**21
    invoke('["revise"]("ok.zip","new.zip",[["new","素材/本文"]],["本文"])', True)
    with zipfile.ZipFile(root / "new.zip") as z:
        assert z.read("new") == b"abc" and "本文" not in z.namelist()
    invoke('["編集保存"]("ok.zip","new.zip",[],[])', False)
    invoke('["revise"]("ok.zip","not-saved.zip",[],["no-such-file"])', False)
    assert not (root / "not-saved.zip").exists()
    with zipfile.ZipFile(root / "ok.zip") as z:
        assert z.read("本文") == b"abc"
print("PASS recursive ZIP, revision, cancellation and transactional extraction")
