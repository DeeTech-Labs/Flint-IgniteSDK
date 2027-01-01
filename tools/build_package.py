#!/usr/bin/env python3
"""Build an indexed v1 Ignite container. JSON sources never execute on the watch."""

import argparse
import hashlib
import json
import struct
from pathlib import Path

REVISION = 0x20261115
HEADER = struct.Struct("<8sHHIIIII32s")
ENTRY = struct.Struct("<IHHIIII")
MAGIC = b"FLIGNIT\0"
FORMAT = 1
MAX_ENTRIES = 1024
MAX_PACKAGE_BYTES = 1024 * 1024
MAX_MANIFEST_BYTES = 4096
TYPES = {
    "manifest": 1,
    "component": 2,
    "resource": 3,
    "ui": 4,
    "lua": 5,
    "locale": 6,
    "signature": 7,
}


def check_outputs(inputs, outputs):
    """Check every destination before any package or image preview is written."""
    def identity(path):
        # FLIM resolves the explicit preview path even when an intermediate
        # directory in a path such as missing/../icon.png does not exist.
        path = path.resolve()
        try:
            info = path.stat()
        except FileNotFoundError:
            return path
        # As in os.path.samefile, distinct names can refer to the same inode.
        return info.st_dev, info.st_ino

    sources = {identity(path) for path in inputs}
    destinations = set()
    for output in outputs:
        key = identity(output)
        if key in sources:
            raise ValueError("output must not overwrite the source project or its inputs")
        if key in destinations:
            raise ValueError("package and preview outputs must use distinct files")
        destinations.add(key)


def check_integrity(data):
    """Check envelope identity and digest only. Runtime validation belongs to ignite-check."""
    if not HEADER.size <= len(data) <= MAX_PACKAGE_BYTES:
        raise ValueError("corrupt package length")
    magic, version, size, revision, length, count, index, flags, digest = HEADER.unpack_from(data)
    if ((magic, version, size, length) != (MAGIC, FORMAT, HEADER.size, len(data))
            or index != HEADER.size or flags != 0 or not 1 <= count <= MAX_ENTRIES
            or index + count * ENTRY.size > length):
        raise ValueError("corrupt or unsupported package header")
    if digest != package_digest(data):
        raise ValueError("corrupt package (SHA-256 mismatch)")
    if revision != REVISION:
        raise ValueError(f"contract 0x{revision:08x} differs from SDK 0x{REVISION:08x}")


def package_digest(data):
    # The last field in the header is zeroed when computing the container digest.
    digest = hashlib.sha256(data[:HEADER.size - 32])
    digest.update(bytes(32))
    digest.update(memoryview(data)[HEADER.size:])
    return digest.digest()


def build(sections):
    sections = sorted(sections, key=lambda e: e[0])
    if (
        not 1 <= len(sections) <= MAX_ENTRIES
        or sum(t == "manifest" for _, t, _ in sections) != 1
    ):
        raise ValueError("exactly one manifest and 1..1024 sections required")
    offset = HEADER.size + ENTRY.size * len(sections)
    entries, payload, previous = bytearray(), bytearray(), 0
    for ident, kind, data in sections:
        if not previous < ident <= 0xFFFFFFFF or not data or kind not in TYPES:
            raise ValueError(
                "unique positive IDs, known types and nonempty sections required"
            )
        if kind == "manifest" and len(data) > MAX_MANIFEST_BYTES:
            raise ValueError("manifest exceeds 4096 bytes")
        if offset + len(data) > MAX_PACKAGE_BYTES:
            raise ValueError("package exceeds 1 MiB")
        entries.extend(
            ENTRY.pack(ident, TYPES[kind], 0, offset, len(data), 0, 0)
        )
        payload.extend(data)
        offset += len(data)
        previous = ident
    header = HEADER.pack(
        MAGIC, FORMAT, HEADER.size, REVISION, offset, len(sections), HEADER.size, 0, bytes(32)
    )
    result = bytearray(header + entries + payload)
    result[HEADER.size - 32:HEADER.size] = package_digest(result)
    return bytes(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "project", type=Path, help="JSON section list: [{id,type,path}]"
    )
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    root = args.project.resolve().parent
    inputs = [args.project]
    sections = []
    for entry in json.loads(args.project.read_text(encoding="utf-8")):
        path = (root / entry["path"]).resolve()
        if not path.is_relative_to(root):
            raise ValueError("section path escapes project")
        inputs.append(path)
        sections.append((entry["id"], entry["type"], path.read_bytes()))
    check_outputs(inputs, [args.output])
    result = build(sections)
    args.output.write_bytes(result)


if __name__ == "__main__":
    main()
