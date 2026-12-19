"""Round-trip test for scripts/squashfs.py (pure-Python SquashFS writer/reader)."""
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import squashfs  # noqa: E402

with tempfile.TemporaryDirectory() as d:
    root = Path(d, "tree")
    (root / "sub" / "deep").mkdir(parents=True)
    (root / "a.txt").write_bytes(b"hello world\n" * 10)
    (root / "sub" / "b.bin").write_bytes(bytes(range(256)) * 300)
    (root / "sub" / "deep" / "c.txt").write_bytes(b"c" * 9000)
    img = squashfs.build_image(root, {"extra.jar": b"PK\x03\x04" + b"x" * 5000})
    print("image size", len(img), "tail magic ok", struct.unpack_from("<I", img, len(img) - 4)[0] == 0x68737173)
    r = squashfs.Reader(img, 0)
    sb = r.sb
    print("sb", {k: sb[k] for k in ("inodes", "root_inode", "bytes_used", "inode_table_start", "directory_table_start", "id_table_start")})
    root_node = r.read_inode(sb["root_inode"])
    print("root entries", [(e[0], hex(e[1]), e[2]) for e in r.entries(root_node)])
    out = Path(d, "out")
    files = r.extract(out)
    print(sorted(files.items()))
    assert (out / "a.txt").read_bytes() == b"hello world\n" * 10
    assert (out / "sub" / "b.bin").read_bytes() == bytes(range(256)) * 300
    assert (out / "sub" / "deep" / "c.txt").read_bytes() == b"c" * 9000
    assert (out / "extra.jar").read_bytes() == b"PK\x03\x04" + b"x" * 5000
    print("round trip OK")
