#!/usr/bin/env python3
"""Generate GNU ld.bfd hot-function order.ld and custom Switch specs from
devkitPro libnx/switch.ld + gt4r/switch/config/order.txt.

Packs GT4R's 60 Hz frame loop, 3D encoder, GLES replay/UBO ring, physics step,
and Mesa/Nouveau draw hot paths immediately after KEEP(*(.crt0)) inside .text
to maximize Cortex-A57 48 KiB L1I and L1/L2 iTLB hit rates on both installed
NSP (NSO) and NRO builds.
"""

from __future__ import annotations

import pathlib
import sys


def parse_order_lines(order_txt: pathlib.Path) -> list[str]:
    entries: list[str] = []
    if not order_txt.is_file():
        return entries
    for raw in order_txt.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("@section:"):
            pat = line[len("@section:"):].strip()
            if pat:
                entries.append(f"\t\t{pat}")
        else:
            sym = line.split()[0]
            entries.append(
                f"\t\t*(.text.{sym} .text.hot.{sym} "
                f".text.{sym}.part.* .text.{sym}.constprop.* .text.{sym}.isra.*)"
            )
    return entries


def generate_order_linker_files(
    dkp_dir: pathlib.Path,
    order_txt: pathlib.Path,
    out_dir: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, int]:
    base_ld = (dkp_dir / "libnx" / "switch.ld").read_text(encoding="utf-8")
    base_specs = (dkp_dir / "libnx" / "switch.specs").read_text(encoding="utf-8")

    entries = parse_order_lines(order_txt)
    anchor = "\t\tKEEP (*(.crt0))"
    if anchor not in base_ld:
        raise RuntimeError(f"Expected anchor {anchor!r} in switch.ld")

    out_dir.mkdir(parents=True, exist_ok=True)
    hot_block = (
        anchor
        + "\n\t\t/* === GT4R hot-function L1I/iTLB packing (order.txt) === */\n"
        + "\n".join(entries)
        + "\n\t\t/* === end GT4R hot-function packing === */"
    )
    out_ld = out_dir / "gt4r_order.ld"
    out_ld.write_text(base_ld.replace(anchor, hot_block, 1), encoding="utf-8")

    ld_posix = str(out_ld.resolve()).replace("\\", "/")
    specs_target = "-T %:getenv(DEVKITPRO /libnx/switch.ld)"
    if specs_target not in base_specs:
        raise RuntimeError(f"Expected {specs_target!r} in switch.specs")
    out_specs = out_dir / "gt4r_switch_order.specs"
    out_specs.write_text(
        base_specs.replace(specs_target, f"-T {ld_posix}", 1),
        encoding="utf-8",
    )
    return out_ld, out_specs, len(entries)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        print("Usage: gen_order_ld.py <dkp_dir> <order_txt> <out_dir>")
        sys.exit(2)
    ld_p, sp_p, n = generate_order_linker_files(
        pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    )
    print(f"[gen_order_ld] generated {ld_p} and {sp_p} ({n} hot-order rules)")
