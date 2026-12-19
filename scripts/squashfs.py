#!/usr/bin/env python3
"""Pure-Python SquashFS 4.0 writer and reader (gzip blocks, no fragments).

Layout follows the Linux kernel format (fs/squashfs/format.txt):

    superblock (96 bytes, offsets relative to the superblock start)
    data area            inodes pad/compress meta blobs in 8 KiB units
    inode table          metadata blocks holding every inode
    directory table      metadata blocks holding directory listings
    fragment table       (absent: `fragments = 0`)
    id table             one metadata block with the uid/gid table

Individual inodes may straddle metadata blocks, so the reader never assumes a
whole inode lives inside one block; writing keeps each inode in one block.

Used by EasyJ2me packaging when mksquashfs is unavailable on the build host
(for example a Windows workstation), and by scripts/test_squashfs.py.
"""
from __future__ import annotations

import gzip
import struct
from dataclasses import dataclass, field
from pathlib import Path

MAGIC = 0x73717368
SUPERBLOCK = struct.Struct("<IIIIIHHHHHHQQQQQQQQ")  # 96 bytes
INODE_CLASSIC = struct.Struct("<HHHHII")  # type, mode, uid, gid, mtime, inode number
DIR_HEADER = struct.Struct("<III")
DIR_ENTRY = struct.Struct("<HhHH")
META = 8192
GZIP_COMPRESSION = 1


class SquashfsError(RuntimeError):
    pass


# --------------------------------------------------------------------------
# Reading
# --------------------------------------------------------------------------


@dataclass
class Node:
    itype: int
    mode: int
    number: int
    dir_start: int = 0
    dir_size: int = 0
    dir_offset: int = 0
    file_size: int = 0
    blocks_start: int = 0
    block_sizes: list[int] = field(default_factory=list)


class Reader:
    """Reads images written by Writer (gzip blocks, extended files, dirs)."""

    SB_FIELDS = (
        "magic", "inodes", "mkfs_time", "block_size", "fragments", "compression",
        "block_log", "flags", "no_ids", "s_major", "s_minor", "root_inode",
        "bytes_used", "id_table_start", "xattr_id_table_start", "inode_table_start",
        "directory_table_start", "fragment_table_start", "lookup_table_start",
    )

    def __init__(self, data: bytes, offset: int = 0):
        self.data = data
        self.base = offset
        self.sb = dict(zip(self.SB_FIELDS, SUPERBLOCK.unpack_from(data, offset)))
        if self.sb["magic"] != MAGIC:
            raise SquashfsError("not a SquashFS image (magic mismatch)")
        if self.sb["s_major"] != 4:
            raise SquashfsError(f"unsupported SquashFS version {self.sb['s_major']}.{self.sb['s_minor']}")
        if self.sb["compression"] != GZIP_COMPRESSION:
            raise SquashfsError(f"compression id {self.sb['compression']} is not gzip")

    def block(self, offset: int) -> tuple[bytes, int]:
        header = struct.unpack_from("<H", self.data, self.base + offset)[0]
        size = header & 0x7FFF
        raw = self.data[self.base + offset + 2:self.base + offset + 2 + size]
        if len(raw) != size:
            raise SquashfsError("truncated metadata block")
        if header & 0x8000:
            return raw, offset + 2 + size
        return gzip.decompress(raw), offset + 2 + size

    META_LIMIT = {1: 32, 3: 32, 2: 32, 9: 64}

    def meta_at(self, start: int, skip: int, nbytes: int) -> bytes:
        pos = start
        while True:
            body, nxt = self.block(pos)
            if skip < len(body):
                break
            skip -= len(body)
            pos = nxt
        parts = [body[skip:]]
        have = len(parts[0])
        while have < nbytes:
            body, nxt = self.block(nxt)
            parts.append(body)
            have += len(body)
        return b"".join(parts)[:nbytes]

    def read_inode(self, ref: int) -> Node:
        start = self.sb["inode_table_start"] + (ref >> 16)
        head = self.meta_at(start, ref & 0xFFFF, INODE_CLASSIC.size)
        itype = struct.unpack_from("<H", head, 0)[0]
        need = self.META_LIMIT.get(itype)
        if need is None:
            raise SquashfsError(f"inode type {itype} is not supported by this reader")
        raw = self.meta_at(start, ref & 0xFFFF, need)
        itype, mode, _uid, _gid, _mtime, number = INODE_CLASSIC.unpack_from(raw, 0)
        if itype == 1:  # basic directory
            dstart, _nlink, dsize, doff = struct.unpack_from("<IIHH", raw, 16)
            return Node(1, mode, number, dir_start=dstart, dir_size=dsize, dir_offset=doff)
        if itype == 9:  # extended file
            bstart, fsize, _sparse, _nlink, _frag, _foff, _xattr = struct.unpack_from("<QQQIIII", raw, 16)
            count = struct.unpack_from("<I", raw, 56)[0]
            # Block size list follows the 64-byte header and may span metadata blocks.
            tail = self.meta_at(start, (ref & 0xFFFF) + 60, count * 4)
            sizes = list(struct.unpack_from(f"<{count}I", tail, 0))
            return Node(9, mode, number, file_size=fsize, blocks_start=bstart, block_sizes=sizes)
        raise SquashfsError(f"inode type {itype} is not supported by this reader")

    def entries(self, node: Node) -> list[tuple[str, int, int]]:
        """Reads directory entries; each header's block applies to its group."""
        start = self.sb["directory_table_start"] + node.dir_start if False else node.dir_start
        # `node.dir_start` is an offset relative to the directory table start.
        table_base = self.sb["directory_table_start"]
        raw = self.meta_at(table_base + node.dir_start, node.dir_offset, node.dir_size)
        out = []
        pos = 0
        while pos + DIR_HEADER.size <= len(raw):
            count, block, _inode = DIR_HEADER.unpack_from(raw, pos)
            pos += DIR_HEADER.size
            for _ in range(count + 1):
                off, delta, itype, size = DIR_ENTRY.unpack_from(raw, pos)
                name_bytes = size + 1
                pos += 8
                if pos + name_bytes > len(raw):
                    raise SquashfsError("directory entry truncated")
                name = raw[pos:pos + name_bytes].decode("utf-8", "replace")
                pos += name_bytes
                out.append((name, (block << 16) | off, itype))
        return out

    def read_file(self, node: Node) -> bytes:
        out = bytearray()
        pos = node.blocks_start
        for size in node.block_sizes:
            length = size & 0xFFFFFF
            raw = self.data[self.base + pos:self.base + pos + length]
            pos += length
            if length == 0:
                out += bytes(self.sb["block_size"])  # sparse block
            elif size & (1 << 24):
                out += raw
            else:
                out += gzip.decompress(raw)
        if len(out) != node.file_size:
            raise SquashfsError("data block sizes do not add up to the file size")
        return bytes(out)

    def extract(self, target: Path) -> dict[str, int]:
        root = self.read_inode(self.sb["root_inode"])
        result: dict[str, int] = {}

        def walk(node: Node, prefix: str) -> None:
            for name, ref, _itype in self.entries(node):
                if name in (".", ".."):
                    continue
                child = self.read_inode(ref)
                path = f"{prefix}{name}"
                if child.itype == 1:
                    (target / path).mkdir(parents=True, exist_ok=True)
                    walk(child, path + "/")
                else:
                    payload = self.read_file(child)
                    out = target / path
                    out.parent.mkdir(parents=True, exist_ok=True)
                    out.write_bytes(payload)
                    if child.mode & 0o111:
                        out.chmod(0o755)
                    result[path] = len(payload)

        walk(root, "")
        return result


# --------------------------------------------------------------------------
# Writing
# --------------------------------------------------------------------------


def _pack_block(payload: bytes) -> bytes:
    """Encodes one metadata block, compressing it when that helps."""
    if len(payload) > META:
        raise SquashfsError("metadata block larger than 8 KiB")
    packed = gzip.compress(payload, compresslevel=9, mtime=0)
    if len(packed) < len(payload):
        return struct.pack("<H", len(packed)) + packed
    return struct.pack("<H", len(payload) | 0x8000) + payload


class Writer:
    """Accumulates files/directories, then produces the image bytes."""

    def __init__(self) -> None:
        self.data_area = bytearray()
        self.inodes: list[bytes] = []
        self.inode_block_of: list[int] = []
        self.current_block = bytearray()
        self.current_start_block = 0
        self.inode_count = 0
        self.dir_meta = bytearray()
        self.dir_block_of: list[int] = []
        self.sizes: dict[int, int] = {}

    # -- inode table ------------------------------------------------------
    def _append_inode(self, body: bytes) -> int:
        """Places an inode in the current metadata block; returns its reference.

        The reference encodes the index of the inode-table metadata block, which
        equals the number of blocks already flushed while this block is open.
        """
        if len(self.current_block) + len(body) > META:
            self.inodes.append(_pack_block(bytes(self.current_block)))
            self.current_block = bytearray()
        block_index = len(self.inodes)
        offset = len(self.current_block)
        self.current_block += body
        return (block_index << 16) | offset

    def _pending(self, block_index: int, offset: int) -> int:
        return (block_index << 16) | offset

    # -- data -------------------------------------------------------------
    def _write_data(self, payload: bytes) -> tuple[int, list[int]]:
        """Appends file data after the superblock; returns (absolute start, sizes)."""
        start = SUPERBLOCK.size + len(self.data_area)
        sizes: list[int] = []
        for pos in range(0, len(payload), META):
            chunk = payload[pos:pos + META]
            packed = gzip.compress(chunk, compresslevel=9, mtime=0)
            if len(packed) < len(chunk):
                sizes.append(len(packed))
                self.data_area += packed
            else:
                sizes.append(len(chunk) | (1 << 24))
                self.data_area += chunk
        return start, sizes

    def add_file(self, payload: bytes, mode: int) -> int:
        self.inode_count += 1
        number = self.inode_count
        start, sizes = self._write_data(payload)
        body = bytearray()
        body += INODE_CLASSIC.pack(9, mode, 0, 0, 0, number)
        body += struct.pack("<QQQIIII", start, len(payload), 0, 1, 0xFFFFFFFF, 0, 0xFFFFFFFF)
        body += struct.pack("<I", len(sizes))
        for size in sizes:
            body += struct.pack("<I", size)
        if len(body) > META:
            raise SquashfsError("inode too large for one metadata block")
        return self._append_inode(bytes(body))

    def add_dir(self, children: list[tuple[str, int, int]], mode: int) -> int:
        """children: (name, inode reference, inode type)."""
        self.inode_count += 1
        number = self.inode_count
        listing = bytearray()
        ordered = sorted(children, key=lambda item: item[0].encode("utf-8"))
        for name, ref, itype in ordered:
            block = ref >> 16
            offset = ref & 0xFFFF
            encoded = name.encode("utf-8")
            # Header with count 0 => the next (count+1) entries share `block`.
            if not listing or listing[-1] != block:
                pass
            listing += DIR_ENTRY.pack(offset, number, itype, len(encoded) - 1) + encoded
        # Group consecutive entries that live in the same inode block under one
        # header, since entries carry no block index of their own.
        grouped = bytearray()
        i = 0
        while i < len(ordered):
            block = ordered[i][1] >> 16
            group = []
            while i < len(ordered) and (ordered[i][1] >> 16) == block:
                group.append(ordered[i])
                i += 1
            grouped += DIR_HEADER.pack(len(group) - 1, block, number)
            for name, ref, itype in group:
                encoded = name.encode("utf-8")
                grouped += DIR_ENTRY.pack(ref & 0xFFFF, number, itype, len(encoded) - 1) + encoded
        if len(grouped) > META:
            raise SquashfsError("directory listing too large for one metadata block")
        dir_start = len(self.dir_meta)
        self.dir_meta += _pack_block(bytes(grouped))
        body = bytearray()
        body += INODE_CLASSIC.pack(1, mode, 0, 0, 0, number)
        body += struct.pack("<IIHH", dir_start, len(ordered), len(grouped), 0)
        return self._append_inode(bytes(body))

    # -- assembly ---------------------------------------------------------
    def finish(self, root_ref: int) -> bytes:
        if self.current_block:
            self.inodes.append(_pack_block(bytes(self.current_block)))
            self.current_block = bytearray()
        # Blocks that only hold inodes referenced by nobody were never flushed;
        # drop the leading unused block(s) so block 0 in the table is used space
        # (the reader resolves refs relative to the inode table start).
        inode_table = b"".join(self.inodes)
        sb_size = SUPERBLOCK.size
        inode_base = sb_size + len(self.data_area)
        dir_base = inode_base + len(inode_table)
        ids = gzip.compress(struct.pack("<II", 0, 0), compresslevel=9, mtime=0)
        id_table = struct.pack("<H", len(ids)) + ids if len(ids) < 8 else struct.pack("<H", 8 | 0x8000) + struct.pack("<II", 0, 0)
        id_base = dir_base + len(self.dir_meta)
        bytes_used = id_base + len(id_table)
        sb = SUPERBLOCK.pack(
            MAGIC, self.inode_count, 0, META, 0, GZIP_COMPRESSION, 13, 0x0010, 1,
            4, 0, root_ref, bytes_used, id_base, 0xFFFFFFFFFFFFFFFF,
            inode_base, dir_base, 0xFFFFFFFFFFFFFFFF, 0xFFFFFFFFFFFFFFFF,
        )
        return bytes(sb) + bytes(self.data_area) + inode_table + bytes(self.dir_meta) + id_table


def build_image(tree: Path | None = None, extra_root: dict[str, bytes] | None = None) -> bytes:
    """Builds an image from `tree` (recursively) plus optional root-level files."""
    writer = Writer()
    extra_root = extra_root or {}

    def walk_dir(path: Path) -> int:
        children: list[tuple[str, int, int]] = []
        for entry in sorted(path.iterdir(), key=lambda p: p.name.encode("utf-8")):
            if entry.is_dir():
                children.append((entry.name, walk_dir(entry), 1))
            elif entry.is_file():
                children.append((entry.name, writer.add_file(entry.read_bytes(), 0o644), 2))
            else:
                raise SquashfsError(f"unsupported entry {entry}")
        return writer.add_dir(children, 0o755)

    root_children: list[tuple[str, int, int]] = []
    for name, payload in sorted(extra_root.items()):
        root_children.append((name, writer.add_file(payload, 0o644), 2))
    if tree is not None:
        for entry in sorted(tree.iterdir(), key=lambda p: p.name.encode("utf-8")):
            if entry.is_dir():
                root_children.append((entry.name, walk_dir(entry), 1))
            elif entry.is_file():
                root_children.append((entry.name, writer.add_file(entry.read_bytes(), 0o644), 2))
            else:
                raise SquashfsError(f"unsupported entry {entry}")
    return writer.finish(writer.add_dir(root_children, 0o755))
