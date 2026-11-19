#!/usr/bin/env python3
"""Build the pinned ARM64 LLVM dependency without local source paths."""
import argparse
import os
from pathlib import Path
import subprocess

REVISION = "8dfdcc7b7bf66834a761bd8de445840ef68e4d1a"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 1, 10))
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent / "builds/deps/llvm"
    work = root / "work-15.0.7-macos26"
    source, build = work / "source", work / "build"
    prefix = Path(os.environ.get("DXMT_LLVM_PREFIX", root / "15.0.7-macos26")).expanduser()
    work.mkdir(parents=True, exist_ok=True)
    if not source.exists():
        subprocess.run([
            "git", "clone", "--depth", "1", "--filter=blob:none", "--sparse",
            "--branch", "llvmorg-15.0.7", "https://github.com/llvm/llvm-project.git", str(source),
        ], check=True)
    revision = subprocess.check_output(["git", "-C", str(source), "rev-parse", "HEAD"], text=True).strip()
    if revision != REVISION:
        raise SystemExit("LLVM source does not match the pinned revision")
    if subprocess.check_output(["git", "-C", str(source), "status", "--porcelain"]):
        raise SystemExit("LLVM source has local changes")
    subprocess.run(["git", "-C", str(source), "sparse-checkout", "set", "llvm", "cmake"], check=True)
    flags = " ".join(
        f"-f{kind}-prefix-map={path}={destination}"
        for path, destination in ((source, "/llvm"), (build, "/llvm-build"))
        for kind in ("file", "debug")
    )
    subprocess.run([
        "cmake", "-G", "Ninja", "-S", str(source / "llvm"), "-B", str(build),
        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_OSX_ARCHITECTURES=arm64",
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=26.0", f"-DCMAKE_INSTALL_PREFIX={prefix}",
        "-DLLVM_HOST_TRIPLE=arm64-apple-darwin", "-DLLVM_TARGETS_TO_BUILD=",
        "-DLLVM_BUILD_TOOLS=OFF", "-DLLVM_INCLUDE_TESTS=OFF",
        "-DLLVM_INCLUDE_EXAMPLES=OFF", "-DLLVM_INCLUDE_BENCHMARKS=OFF",
        "-DLLVM_ENABLE_ASSERTIONS=ON", "-DLLVM_ENABLE_ZSTD=OFF", "-DLLVM_ENABLE_ZLIB=OFF",
        "-DBUG_REPORT_URL=https://github.com/3Shain/dxmt", "-DPACKAGE_VENDOR=DXMT",
        "-DLLVM_VERSION_PRINTER_SHOW_HOST_TARGET_INFO=OFF",
        f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_CXX_FLAGS={flags}",
    ], check=True)
    subprocess.run(["cmake", "--build", str(build), "-j", str(args.jobs)], check=True)
    subprocess.run(["cmake", "--install", str(build)], check=True)
    print(f"LLVM installed in {prefix}")


if __name__ == "__main__":
    main()
