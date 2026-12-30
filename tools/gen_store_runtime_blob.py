"""Embed an already built native Store launcher; does not run or send it."""
from pathlib import Path
import sys

source, output = (Path(arg).resolve() for arg in sys.argv[1:])
path = source.as_posix()
binary = source.read_bytes()
if any(c in path for c in '\r\n"') or not binary.startswith(b'\x7fELF'):
    raise SystemExit('Expected a valid ELF path')
if any(marker not in binary for marker in (b'http://127.0.0.1:8844',
        b'/api/store/session', b'/data/pkgmgr/store/native-token')):
    raise SystemExit('Expected the PKG Manager local-session Store profile, not the standalone Store ELF')
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text('.section .rodata\n.balign 16\n.global pkgmgr_store_elf\n'
    '.global pkgmgr_store_elf_end\npkgmgr_store_elf:\n.incbin "' + path +
    '"\npkgmgr_store_elf_end:\n.section .note.GNU-stack,"",@progbits\n')
