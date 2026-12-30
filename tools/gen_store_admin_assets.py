#!/usr/bin/env python3
"""Embed the built Store admin UI without serving arbitrary filesystem paths."""
import pathlib
import sys

MIME = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8',
        '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml', '.png': 'image/png',
        '.woff2': 'font/woff2', '.ico': 'image/x-icon'}


def generate(root, output):
    root = pathlib.Path(root).resolve()
    if not (root / 'index.html').is_file():
        raise ValueError('Build the Store admin UI first: missing index.html')
    lines = ['/* Generated; do not edit. */', '#ifndef PKGMGR_STORE_ADMIN_ASSETS_H',
             '#define PKGMGR_STORE_ADMIN_ASSETS_H', '#include <stddef.h>',
             'typedef struct { const char *path; const char *mime; const unsigned char *data; size_t size; } store_admin_asset_t;']
    entries = []
    for path in sorted(root.rglob('*')):
        if not path.is_file():
            continue
        if path.is_symlink() or not path.resolve().is_relative_to(root):
            raise ValueError('Asset must stay inside build output')
        relative = path.relative_to(root).as_posix()
        if any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-' for c in relative):
            raise ValueError('Unexpected asset filename')
        if path.suffix not in MIME:
            raise ValueError('Unsupported asset type: ' + relative)
        data = path.read_bytes()
        symbol = 'store_admin_data_' + str(len(entries))
        lines.append(f'static const unsigned char {symbol}[] = {{')
        for start in range(0, len(data), 24):
            lines.append(','.join(str(b) for b in data[start:start + 24]) + ',')
        lines.append('0};')
        entries.append(f'{{"/admin/{relative}", "{MIME[path.suffix]}", {symbol}, {len(data)}}}')
    lines += ['static const store_admin_asset_t store_admin_assets[] = {', ',\n'.join(entries),
              '};', '#define STORE_ADMIN_ASSET_COUNT (sizeof(store_admin_assets) / sizeof(store_admin_assets[0]))', '#endif', '']
    output = pathlib.Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text('\n'.join(lines), encoding='utf-8')


if __name__ == '__main__':
    generate(sys.argv[1], sys.argv[2])
