#!/usr/bin/env python3
"""Fail when a shared Dobby library exports a symbol outside the public API.

The public surface is the set of Dobby-prefixed functions declared in
include/dobby.h plus the allowlist in scripts/exported-symbols.txt. Anything
else means an internal helper leaked into the ABI by accident.
"""
import argparse
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PUBLIC_NAME = re.compile(r"\b(Dobby[A-Za-z0-9_]+|dobby_[a-z0-9_]+)\s*\(")
DYNAMIC_TYPES = set("TWBDRAV")


def public_symbols(header):
    """Names declared as Dobby functions in the public header."""
    return set(PUBLIC_NAME.findall(Path(header).read_text(errors="ignore")))


def exported_symbols(nm_output):
    """Global defined symbols from llvm-nm -D --defined-only output."""
    names = set()
    for line in nm_output.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[-2] in DYNAMIC_TYPES:
            names.add(parts[-1].split("@")[0])
    return names


def unexpected_symbols(nm_output, public, allowed):
    """Exported symbols that are neither public API nor allowlisted."""
    return sorted(exported_symbols(nm_output) - set(public) - set(allowed))


def load_allowlist(path):
    entries = set()
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            entries.add(line)
    return entries


def find_nm(explicit=None, ndk=None):
    if explicit:
        return explicit
    ndk = ndk or os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    if ndk:
        matches = sorted(Path(ndk).glob("toolchains/llvm/prebuilt/*/bin/llvm-nm"))
        if matches:
            return str(matches[0])
    return "llvm-nm"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("libraries", nargs="+", type=Path, help="shared libraries to inspect")
    parser.add_argument("--nm", help="llvm-nm executable")
    parser.add_argument("--ndk", help="Android NDK root used to locate llvm-nm")
    parser.add_argument("--header", type=Path, default=ROOT / "include" / "dobby.h")
    parser.add_argument("--allowlist", type=Path, default=ROOT / "scripts" / "exported-symbols.txt")
    args = parser.parse_args()
    nm = find_nm(args.nm, args.ndk)
    public = public_symbols(args.header)
    allowed = load_allowlist(args.allowlist)
    failed = False
    for library in args.libraries:
        output = subprocess.run([nm, "-D", "--defined-only", str(library)], capture_output=True, text=True, check=True)
        unexpected = unexpected_symbols(output.stdout, public, allowed)
        if unexpected:
            failed = True
            print(f"{library}: unexpected exported symbols:")
            for symbol in unexpected:
                print(f"  {symbol}")
        else:
            print(f"{library}: exports match the public API and allowlist")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())