#!/usr/bin/env python3
"""Enforce the module dependency matrix recorded in docs/adr/0005."""
import argparse
import re
from pathlib import Path

# Module -> modules it may include from src/.
ALLOWED = {
    "api": {"core", "support"},
    "core": {"architecture", "platform", "support"},
    "backend": {"architecture", "core", "memory", "support"},
    "architecture": {"support"},
    "memory": {"platform", "support"},
    "runtime": {"core", "support"},
    "platform": {"support"},
    "plugins": {"core", "runtime", "support"},
    "support": set(),
}
MODULES = set(ALLOWED)
SOURCE_SUFFIXES = (".cc", ".cpp", ".c", ".h", ".hpp", ".S")
INCLUDE = re.compile(r'#include\s+"([^"]+)"')


def violations(root):
    """Yield (file, include, edge) for every include outside the matrix."""
    src = Path(root) / "src"
    for path in sorted(src.rglob("*")):
        if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
            continue
        module = path.relative_to(src).parts[0]
        if module not in MODULES:
            continue
        for include in INCLUDE.findall(path.read_text(errors="ignore")):
            target = include.split("/")[0]
            if target in MODULES and target != module and target not in ALLOWED[module]:
                yield path, include, f"{module} -> {target}"


def check(root):
    found = list(violations(root))
    if found:
        details = "\n".join(f"  {p}: {inc} ({edge})" for p, inc, edge in found)
        raise ValueError(f"module boundary violations:\n{details}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", nargs="?", default=Path(__file__).resolve().parents[1], type=Path)
    args = parser.parse_args()
    found = list(violations(args.root))
    for path, include, edge in found:
        print(f"{path}: {include} ({edge})")
    return 1 if found else 0


if __name__ == "__main__":
    raise SystemExit(main())