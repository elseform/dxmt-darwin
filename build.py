#!/usr/bin/env python3
"""Build DXMT native libraries."""
import argparse
import os
from pathlib import Path
import subprocess

DXMT_DIR = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reconfigure", action="store_true", help="Force meson reconfigure")
    args = parser.parse_args()

    build_dir = DXMT_DIR / "build/native"
    toolchains = Path(os.environ.get(
        "DXMT_LLVM_PREFIX", DXMT_DIR.parent / "builds/deps/llvm/15.0.7-macos26"
    )).expanduser().resolve()
    if not (toolchains / "lib/libLLVMCore.a").is_file():
        raise SystemExit("LLVM dependency missing; run python3 build-llvm.py first")

    env = dict(os.environ, MACOSX_DEPLOYMENT_TARGET="26.0")
    env.setdefault("CCACHE_BASEDIR", str(DXMT_DIR))
    env.setdefault("CCACHE_NOHASHDIR", "1")

    configured = (build_dir / "build.ninja").is_file() and (build_dir / "meson-private/coredata.dat").is_file()
    if not configured or args.reconfigure:
        setup_cmd = [
            "meson", "setup", str(build_dir), str(DXMT_DIR),
            "--buildtype=release", "--strip", "--prefix=/",
            "-Denable_nvapi=true", "-Denable_nvngx=false",
            f"-Dnative_llvm_path={toolchains}",
        ]
        if configured:
            setup_cmd.append("--reconfigure")
        subprocess.run(setup_cmd, cwd=DXMT_DIR, env=env, check=True)

    ninja = subprocess.run(["ninja", "-C", str(build_dir)], cwd=DXMT_DIR, env=env,
                           check=True, capture_output=True, text=True)
    print(ninja.stdout, end="")
    # Run the native tests when DXMT changed or the last run did not pass.
    # A failure stops the engine build.
    passed = build_dir / ".native-tests-passed"
    # version.h and the symbol files regenerate on every build; only a compile
    # or link means the code changed.
    changed = any(word in ninja.stdout for word in (" Compiling ", " Linking "))
    if changed or not passed.is_file():
        passed.unlink(missing_ok=True)
        tests = subprocess.run(["meson", "test", "-C", str(build_dir), "--no-rebuild", "--print-errorlogs"],
                               cwd=DXMT_DIR, env=env)
        if tests.returncode:
            raise SystemExit(f"DXMT native tests failed; see {build_dir / 'meson-logs/testlog.txt'}")
        passed.touch()
    print(f"\nDXMT built successfully in: {build_dir}")


if __name__ == "__main__":
    main()
