#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The Blueberry Pie OS Authors
import argparse
from pathlib import Path
import struct

p = argparse.ArgumentParser(description="Check that a pie-gpud driver bundle or its shared library uses only the "
                            "driver ABI, the shared library, libSystem and frameworks")
p.add_argument("--sdk", type=Path, required=True)
p.add_argument("--loader", type=Path, required=True)
p.add_argument("--exports", type=Path)
p.add_argument("--bundle", type=Path)
p.add_argument("--library", type=Path)
p.add_argument("--core", type=Path)
p.add_argument("--core-name")
p.add_argument("--users", type=Path, nargs="+")
a = p.parse_args()
if bool(a.bundle) == bool(a.library) or (a.bundle and (not a.exports or bool(a.core) != bool(a.core_name) or a.users)) \
        or (a.library and (a.core or not (bool(a.exports) == bool(a.core_name) == bool(a.users)))):
    p.error("give --bundle with --exports, and --core with --core-name; "
            "or give --library, with --exports, --core-name and --users together")


def thin_data(path):
    data = path.read_bytes()
    if len(data) < 32:
        raise SystemExit("Truncated object: " + str(path))
    fat_magic = struct.unpack_from(">I", data)[0]
    if fat_magic in (0xCAFEBABE, 0xCAFEBABF):
        count = struct.unpack_from(">I", data, 4)[0]
        stride = 32 if fat_magic == 0xCAFEBABF else 20
        for i in range(count):
            offset = 8 + i * stride
            cpu = struct.unpack_from(">I", data, offset)[0]
            if cpu == 0x0100000C:
                start, size = struct.unpack_from(">QQ" if stride == 32 else ">II", data, offset + 8)
                data = data[start:start + size]
                break
        else:
            raise SystemExit("No arm64 slice: " + str(path))
    if len(data) < 32:
        raise SystemExit("Truncated arm64 object: " + str(path))
    magic, cpu = struct.unpack_from("<II", data)
    if magic != 0xFEEDFACF or cpu != 0x0100000C:
        raise SystemExit("Expected an arm64 Mach-O: " + str(path))
    return data


def trie_symbols(data):
    names = set()

    def uleb(offset):
        value, shift = 0, 0
        while offset < len(data) and shift < 64:
            byte = data[offset]
            offset += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value, offset
            shift += 7
        raise SystemExit("Malformed export trie integer")

    def visit(offset, prefix, ancestors):
        if offset in ancestors or offset >= len(data):
            raise SystemExit("Malformed export trie node")
        terminal, cursor = uleb(offset)
        if terminal:
            names.add(prefix)
        cursor += terminal
        if cursor >= len(data):
            raise SystemExit("Truncated export trie node")
        count = data[cursor]
        cursor += 1
        for _ in range(count):
            end = data.index(b"\0", cursor)
            label = data[cursor:end].decode()
            child, cursor = uleb(end + 1)
            visit(child, prefix + label, ancestors | {offset})

    visit(0, "", set())
    return names


def symbols(path, exported=False):
    data = thin_data(path)
    count = struct.unpack_from("<I", data, 16)[0]
    offset = 32
    symtab = None
    trie = None
    for _ in range(count):
        command, length = struct.unpack_from("<II", data, offset)
        if length < 8 or offset + length > len(data):
            raise SystemExit("Malformed load command: " + str(path))
        if command == 2:
            symtab = struct.unpack_from("<4I", data, offset + 8)
        if command in (0x22, 0x80000022):
            trie = struct.unpack_from("<II", data, offset + 40)
        if command == 0x80000033:
            trie = struct.unpack_from("<II", data, offset + 8)
        offset += length
    if exported and trie and trie[1]:
        start, size = trie
        if start + size > len(data):
            raise SystemExit("Malformed export trie: " + str(path))
        return trie_symbols(data[start:start + size])
    if symtab is None:
        raise SystemExit("No symbol table: " + str(path))
    symoff, nsyms, stroff, strsize = symtab
    if symoff + nsyms * 16 > len(data) or stroff + strsize > len(data):
        raise SystemExit("Malformed symbol table: " + str(path))
    names = set()
    for i in range(nsyms):
        string, type_, section, description, value = struct.unpack_from("<IBBHQ", data, symoff + i * 16)
        if type_ & 0xE0 or not type_ & 1 or (type_ & 0x0E) == 0:
            continue
        if exported and type_ & 0x10:
            continue
        if string >= strsize:
            raise SystemExit("Malformed symbol name: " + str(path))
        end = data.index(b"\0", stroff + string, stroff + strsize)
        names.add(data[stroff + string:end].decode())
    return names


def load_commands(data):
    count = struct.unpack_from("<I", data, 16)[0]
    offset = 32
    for _ in range(count):
        command, length = struct.unpack_from("<II", data, offset)
        if length < 8 or offset + length > len(data):
            raise SystemExit("Malformed load command")
        yield command, data[offset:offset + length]
        offset += length


def undefined(path):
    data = thin_data(path)
    filetype = struct.unpack_from("<I", data, 12)[0]
    dylibs = []
    symtab = None
    for command, body in load_commands(data):
        if command in (0xC, 0x80000018, 0x8000001F, 0x80000023):
            start = struct.unpack_from("<I", body, 8)[0]
            dylibs.append(body[start:body.index(b"\0", start)].decode())
        if command == 2:
            symtab = struct.unpack_from("<4I", body, 8)
    if symtab is None:
        raise SystemExit("No symbol table: " + str(path))
    symoff, nsyms, stroff, strsize = symtab
    result = []
    for i in range(nsyms):
        string, type_, section, description, value = struct.unpack_from("<IBBHQ", data, symoff + i * 16)
        if type_ & 0xE0 or (type_ & 0x0E) != 0 or not type_ & 1:
            continue
        end = data.index(b"\0", stroff + string, stroff + strsize)
        result.append((data[stroff + string:end].decode(), description >> 8 & 0xFF))
    return filetype, dylibs, result


def library_exports(install_name, cache={}):
    if install_name not in cache:
        path = a.sdk / install_name.lstrip("/")
        names = set()
        if install_name == "/usr/lib/libSystem.B.dylib":
            libraries = list(a.sdk.rglob("libSystem*.dylib"))
            libraries += [f for f in a.sdk.rglob("*.dylib") if f.parent.name == "system"]
            for f in sorted({f.resolve() for f in libraries if f.is_file()}):
                names.update(symbols(f, exported=True))
        else:
            if not path.is_file() and ".framework/" in install_name:
                framework = install_name.split(".framework/")[0] + ".framework"
                path = a.sdk / framework.lstrip("/") / Path(framework).stem
            if path.is_file():
                names = symbols(path, exported=True)
        cache[install_name] = names
    return cache[install_name]


loader = symbols(a.loader, exported=True)
binary = a.bundle or a.library
label = "bundle" if a.bundle else "library"
filetype, dylibs, imports = undefined(binary)
if filetype != (8 if a.bundle else 6):
    raise SystemExit("%s: filetype=%d expected=%d" % (label, filetype, 8 if a.bundle else 6))
exported = symbols(binary, exported=True)
listed = {line.strip() for line in a.exports.read_text().splitlines() if line.strip() and not line.startswith("#")} \
    if a.exports else set()
if a.bundle:
    if exported != listed:
        raise SystemExit("bundle: exports " + ", ".join(sorted(exported)) + " expected " + ", ".join(sorted(listed)))
elif "_gpud_driver_entry" in exported:
    raise SystemExit("library: exports _gpud_driver_entry")
elif a.exports:
    if exported != listed:
        raise SystemExit("library: exports unlisted " + ", ".join(sorted(exported - listed)) + "; misses " +
                         ", ".join(sorted(listed - exported)))
    used = set()
    for user in a.users:
        _, user_dylibs, user_imports = undefined(user)
        used |= {name for name, ordinal in user_imports
                 if 1 <= ordinal <= len(user_dylibs) and user_dylibs[ordinal - 1] == a.core_name}
    if used != listed:
        raise SystemExit("library: exports no bundle imports " + ", ".join(sorted(listed - used)) +
                         "; bundles import unlisted " + ", ".join(sorted(used - listed)))
core = symbols(a.core, exported=True) if a.core else set()
problems = []
counts = {}
for name, ordinal in imports:
    if ordinal == 0xFF and a.bundle:
        source = "pie-gpud"
        if name not in loader:
            problems.append(name + " from pie-gpud, which does not export it")
    elif ordinal == 0xFE and a.library:
        source = "pie-gpud"
        if name not in loader:
            problems.append(name + " looked up in pie-gpud, which does not export it")
    elif 1 <= ordinal <= len(dylibs):
        source = dylibs[ordinal - 1]
        if a.core_name and source == a.core_name:
            if name not in core:
                problems.append(name + " not exported by " + source)
        elif source != "/usr/lib/libSystem.B.dylib" and not source.startswith("/System/Library/Frameworks/"):
            problems.append(name + " from " + source)
        elif name not in library_exports(source):
            problems.append(name + " not exported by " + source)
    else:
        source = "ordinal %d" % ordinal
        problems.append(name + " from " + source)
    counts[source] = counts.get(source, 0) + 1
if problems:
    raise SystemExit("%s imports outside the ABI, the shared library, libSystem and frameworks:\n  " % label +
                     "\n  ".join(problems))
print("%s %s: exports %s; imports %s" % (label, binary.name,
      ", ".join(sorted(exported)) if a.bundle else "%d symbols%s" % (len(exported), ", all imported by the bundles" if a.users else ""),
      ", ".join("%s=%d" % (k, v) for k, v in sorted(counts.items()))))
