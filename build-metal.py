#!/usr/bin/env python3
"""Compile Metal without recording the machine's main-file path in AIR metadata."""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parent
output = Path(sys.argv[1]).absolute()
source = Path(sys.argv[2]).absolute().relative_to(root)
contents = f'#line 1 "{source.as_posix()}"\n'.encode() + (root / source).read_bytes()
subprocess.run([
    "xcrun", "-sdk", "macosx", "metal",
    f"-ffile-prefix-map={root}=/dxmt", f"-fdebug-prefix-map={root}=/dxmt",
    f"-ffile-prefix-map={Path.cwd()}=/dxmt-build",
    f"-fdebug-prefix-map={Path.cwd()}=/dxmt-build",
    # Metal's air.source_file_name ignores prefix maps for real input files.
    # Stdin omits that metadata; #line retains portable diagnostics/__FILE__,
    # and -iquote preserves includes relative to the original source directory.
    "-iquote", str((root / source).parent), "-x", "metal",
    "-o", str(output), "-c", "-", *sys.argv[3:],
], input=contents, cwd=root, check=True)
