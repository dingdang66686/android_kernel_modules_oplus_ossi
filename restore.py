#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Assemble or verify the PEYM00 modules from pinned source trees."""
import argparse
import hashlib
from collections import defaultdict
from typing import NamedTuple
from pathlib import Path
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FOLDERS = ('modules', 'midgard')


class Manifest(NamedTuple):
    sources: dict
    local: list
    imports: dict
    transforms: dict
    headers: dict


def require(ok, message):
    if not ok:
        raise ValueError(message)


def rows(name, width):
    lines = (HERE / name).read_text(encoding='utf-8').splitlines()
    require(lines, f'{name} is empty')
    for i, line in enumerate(lines, 1):
        fields = line.split('\t')
        require(len(fields) == width and all(fields), f'{name}:{i}: invalid record')
        yield fields


def relative(name):
    path = Path(name)
    require(not path.is_absolute() and path.parts and '..' not in path.parts
            and path.as_posix() == name and '\\' not in name, f'Invalid path: {name}')
    return path


def source_files():
    # Do not copy local editor backups or generated Kbuild objects from a clone.
    if (HERE / '.git').exists():
        files = subprocess.check_output(
            ['git', '-C', HERE, 'ls-files', '-z', '--', *FOLDERS], text=True)
        return [relative(f) for f in files.split('\0') if f]
    return [p.relative_to(HERE) for f in FOLDERS for p in (HERE / f).rglob('*')
            if not p.is_dir() or p.is_symlink()]


def manifest():
    sources = {}
    for name, rev, url in rows('sources.tsv', 3):
        require(len(relative(name).parts) == 1 and name not in sources
                and re.fullmatch('[0-9a-f]{40}', rev), f'Invalid source: {name}')
        sources[name] = rev, url

    local = source_files()
    for path in local:
        p = HERE / path
        require(p.is_file() and p.resolve() == p, f'Invalid local source: {path}')
    seen = set(local)
    imports = defaultdict(list)
    for dest, name, src, oid in rows('imports.tsv', 4):
        target = relative(dest)
        require(len(target.parts) >= 2 and target.parts[0] in FOLDERS
                and target not in seen, f'Invalid or duplicate target: {target}')
        require(name in sources and re.fullmatch('[0-9a-f]{40}', oid),
                f'Invalid import for {target}')
        imports[name].append((target, relative(src), oid))
        seen.add(target)
    require(imports.keys() == sources.keys(), 'Unused or missing source tree')
    for path in seen:
        require(seen.isdisjoint(path.parents), f'File used as a directory: {path}')
    transforms = {}
    patches = set()
    imported = seen.difference(local)
    for path, mode, digest in rows('transforms.tsv', 3):
        target = relative(path)
        require(target in imported and target not in transforms
                and mode in ('lf', 'patch', 'lf+patch')
                and re.fullmatch('[0-9a-f]{64}', digest), f'Invalid transform: {target}')
        if 'patch' in mode:
            patches.add(HERE / 'patches' / (path + '.diff'))
        transforms[target] = mode, digest
    require(patches == set((HERE / 'patches').rglob('*.diff')),
            'Missing or unreferenced patch')

    headers = defaultdict(dict)
    for name, path, oid in rows('headers.tsv', 3):
        header = relative(path)
        require(name in sources and header not in headers[name]
                and re.fullmatch('[0-9a-f]{40}', oid), f'Invalid header: {path}')
        headers[name][header] = oid
    return Manifest(sources, local, imports, transforms, headers)


def check_heads(root, sources):
    for name, (rev, url) in sources.items():
        head = subprocess.check_output(
            ['git', '-C', root / name, 'rev-parse', 'HEAD'], text=True).strip()
        require(head == rev, f'{name}: expected {rev} from {url}, found {head}')


def check_headers(root, headers):
    # Unlike imports, Kbuild reads these directly from the checked-out files.
    for name, entries in headers.items():
        tree = (root / name).resolve()
        for path in entries:
            p = tree / path
            require(p.is_file() and p.resolve().is_relative_to(tree),
                    f'Missing or external Kbuild dependency: {p}')
        ids = subprocess.check_output(
            ['git', '-C', tree, 'hash-object', '--no-filters', '--', *entries],
            text=True).splitlines()
        for path, oid in zip(entries, ids, strict=True):
            require(entries[path] == oid, f'Kbuild header differs: {tree / path}')
        print(name, len(ids), 'verified Kbuild headers')


def read_blob(git, rev, src, oid):
    git.stdin.write(f'{rev}:{src}\n'.encode())
    git.stdin.flush()
    info = git.stdout.readline().split()
    require(len(info) == 3 and info[:2] == [oid.encode(), b'blob'],
            f'Missing or unexpected Git object: {src}')
    size = int(info[2])
    data = git.stdout.read(size)
    require(len(data) == size and git.stdout.read(1) == b'\n',
            f'Truncated Git object: {src}')
    return data


def transform(dest, data, mode, digest):
    if 'lf' in mode:
        data = data.replace(b'\r\n', b'\n')
    if 'patch' in mode:
        patch = HERE / 'patches' / (str(dest) + '.diff')
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'source'
            path.write_bytes(data)
            subprocess.run(['patch', '--silent', '--batch', '--forward', '--fuzz=0',
                            '--input', patch, path.name], cwd=temp, check=True)
            data = path.read_bytes()
    require(hashlib.sha256(data).hexdigest() == digest,
            f'Unexpected result after {mode}: {dest}')
    return data


def assemble(root, out, records, verify):
    def process(dest, data):
        p = out / dest
        if verify:
            require(p.is_file() and p.resolve() == p and p.read_bytes() == data,
                    f'Missing or changed file: {p}')
        else:
            p.parent.mkdir(parents=True, exist_ok=True)
            with p.open('xb') as f:
                f.write(data)

    for path in records.local:
        process(path, (HERE / path).read_bytes())
    for name, entries in records.imports.items():
        with subprocess.Popen(['git', '-C', root / name, 'cat-file', '--batch'],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as git:
            for dest, src, oid in entries:
                data = read_blob(git, records.sources[name][0], src, oid)
                if dest in records.transforms:
                    data = transform(dest, data, *records.transforms[dest])
                process(dest, data)
            git.stdin.close()
            require(git.wait() == 0, f'git cat-file failed for {name}')
        print(name, len(entries), 'verified imports')
    print(len(records.local), 'local files')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('workspace', type=Path, nargs='?')
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--check', action='store_true', help='check local manifests only')
    modes.add_argument('--headers', action='store_true', help='verify external Kbuild headers')
    modes.add_argument('--verify', action='store_true', help='verify the existing assembled tree')
    args = parser.parse_args()
    if args.check != (args.workspace is None):
        parser.error('supply WORKSPACE except with --check')
    records = manifest()
    if args.check:
        print('Source manifests OK,', sum(map(len, records.imports.values())),
              'imports and', len(records.local), 'local files')
        return
    root = args.workspace.resolve(strict=True)
    check_heads(root, records.sources)
    if args.headers:
        check_headers(root, records.headers)
        return
    out = root / 'kernel_ossi_mainline/ossi-7.3'
    if args.verify:
        assemble(root, out, records, True)
        return
    for folder in FOLDERS:
        p = out / folder
        require(not p.exists() and not p.is_symlink(), f'Output already exists: {p}')
    out.mkdir(parents=True, exist_ok=True)
    # A bad input must not leave partially assembled directories in the build tree.
    with tempfile.TemporaryDirectory(dir=out) as staging:
        temp = Path(staging)
        assemble(root, temp, records, False)
        for folder in FOLDERS:
            (temp / folder).rename(out / folder)


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        raise SystemExit(str(exc)) from exc
