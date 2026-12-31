"""Build a deterministic Ziran asset pack from a directory of app assets."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile


def _paths(root):
    # Path.rglob may silently skip inaccessible directories.
    for child in root.iterdir():
        yield child
        if not child.is_symlink() and child.is_dir():
            yield from _paths(child)


def pack(root: Path, output: Path, *, allow_file_links=False):
    """Write a web-compatible pack and return relative paths and byte ranges.

    Directory names map to None in the build-time index only. A build sandbox
    may supply its declared files as links, never follow directory links.
    """
    root = root.resolve(strict=True)
    if not root.is_dir() or output.resolve().is_relative_to(root):
        raise ValueError('Choose an asset directory and an output outside it')
    entries = {}
    files = []
    for path in sorted(_paths(root), key=lambda p: p.relative_to(root).as_posix()):
        name = path.relative_to(root).as_posix()
        key = 'assets/' + name
        if len(key.encode()) > 1024 or any(ord(c) < 32 or c in ('\\', chr(127)) for c in key):
            raise ValueError(f'Invalid asset name {name!r}')
        if path.is_symlink() and not (allow_file_links and path.is_file()):
            raise ValueError(f'Unexpected asset link {name!r}')
        entries[name] = None
        if path.is_dir():
            continue
        size = path.stat().st_size
        if not path.is_file() or not 1 <= size <= 64 * 1024 * 1024:
            raise ValueError(f'Invalid asset file or size for {name!r}')
        files.append((key, size))

    header = json.dumps(files, ensure_ascii=False, separators=(',', ':')).encode() + b'\n'
    with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as stream:
        temp = Path(stream.name)
        try:
            stream.write(header)
            for key, size in files:
                name = key.removeprefix('assets/')
                start = stream.tell()
                with (root / name).open('rb') as source:
                    shutil.copyfileobj(source, stream)
                if stream.tell() != start + size:
                    raise ValueError(f'Asset changed during packing: {name!r}')
                entries[name] = (start, start + size)
            stream.close()
            temp.replace(output)
        finally:
            temp.unlink(missing_ok=True)
    return entries


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    pack(args.root, args.output)
