#!/usr/bin/env python3
"""Patch unreachable ARMv9 SME/GCS instructions emitted by devkitA64 GCC 16 libgcc.

GCC 16.1.0 libgcc builds _Unwind_RaiseException* with:
  1. Runtime-guarded ARMv9.4 GCS instructions (`chkfeat x16` + `mrs x1, gcspr_el0` / `gcspopm`).
  2. Runtime-guarded ARMv9.2 SME cleanup functions (`__arm_za_disable` / `__arm_tpidr2_save`)
     containing `mrs/msr tpidr2_el0`, `smstop za`, and ZA save ops.

On Nintendo Switch (ARMv8.0 Cortex-A57 / Tegra X1 & T239) neither GCS nor SME exists, so
these paths are guaranteed dead at runtime. However, Ryujinx's ARMeilleure JIT eagerly
translates every basic block in a called function and throws System.NotImplementedException
on the very first C++ exception throw.

This post-link patcher neutralizes ONLY those dead libgcc ARMv9 instructions in .text:
  - Patches `__arm_za_disable` / `__arm_tpidr2_save` bodies to `ret` + `nop`s.
  - Patches `chkfeat x16` and its guarded `mrs x1, gcspr_el0` / `gcspopm` to `nop`.
  - Audits the entire `.text` section to confirm zero remaining ARMv9 SME/GCS ops.
"""

import struct
import sys
from pathlib import Path

CHKFEAT_X16 = 0xD503251F
MRS_GCSPR_EL0_X1 = 0xD53B2521
GCSPOPM = 0xD52B773F
NOP = 0xD503201F
RET = 0xD65F03C0

SME_FUNC_NAMES = {
    "__arm_za_disable",
    "__libgcc_arm_za_disable",
    "__arm_tpidr2_save",
    "__libgcc_arm_tpidr2_save",
}

FORBIDDEN_ARMV9 = {
    CHKFEAT_X16: "chkfeat x16",
    MRS_GCSPR_EL0_X1: "mrs x1, gcspr_el0",
    GCSPOPM: "gcspopm",
    0xD53BD0AE: "mrs x14, tpidr2_el0",
    0xD51BD0BF: "msr tpidr2_el0, xzr",
    0xD503447F: "smstop za",
}


def parse_sections(data: bytes):
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise RuntimeError("Not an ELF64 little-endian binary")
    e_shoff = struct.unpack_from("<Q", data, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 58)
    shstr_off, shstr_sz = struct.unpack_from("<QQ", data, e_shoff + e_shstrndx * e_shentsize + 24)
    shstr = data[shstr_off : shstr_off + shstr_sz]
    sections = []
    for i in range(e_shnum):
        ent = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = (
            struct.unpack_from("<IIQQQQIIQQ", data, ent)
        )
        end = shstr.find(b"\x00", sh_name)
        name = shstr[sh_name:end].decode("ascii", errors="replace")
        sections.append(
            {
                "index": i,
                "name": name,
                "type": sh_type,
                "addr": sh_addr,
                "offset": sh_offset,
                "size": sh_size,
                "link": sh_link,
                "entsize": sh_entsize,
            }
        )
    return sections


def patch_elf(path: Path) -> None:
    buf = bytearray(path.read_bytes())
    sections = parse_sections(buf)
    text = next((s for s in sections if s["name"] == ".text"), None)
    if text is None:
        raise RuntimeError(".text section not found in ELF")
    text_addr = text["addr"]
    text_off = text["offset"]
    text_sz = text["size"]

    # 1. Neutralize GCC 16 libgcc SME helper stubs (__arm_za_disable / __arm_tpidr2_save).
    sme_ranges = []
    for sec in sections:
        if sec["type"] != 2 or sec["entsize"] < 24:  # SHT_SYMTAB
            continue
        str_sec = sections[sec["link"]]
        strtab = buf[str_sec["offset"] : str_sec["offset"] + str_sec["size"]]
        count = sec["size"] // sec["entsize"]
        for i in range(count):
            ent = sec["offset"] + i * sec["entsize"]
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", buf, ent)
            end = strtab.find(b"\x00", st_name)
            name = bytes(strtab[st_name:end]).decode("ascii", errors="replace")
            if name in SME_FUNC_NAMES and st_shndx == text["index"] and st_size >= 4:
                rel = st_value - text_addr
                if 0 <= rel and rel + st_size <= text_sz:
                    sme_ranges.append((name, rel, st_size))

    sme_patched = 0
    seen_rel = set()
    for name, rel, sz in sme_ranges:
        if rel in seen_rel:
            continue
        seen_rel.add(rel)
        off = text_off + rel
        struct.pack_into("<I", buf, off, RET)
        for p in range(off + 4, off + (sz & ~3), 4):
            struct.pack_into("<I", buf, p, NOP)
        sme_patched += 1

    # 2. Neutralize chkfeat x16 and its guarded GCS instructions in _Unwind_*.
    gcs_patched = 0
    chkfeat_offsets = []
    for rel in range(0, text_sz, 4):
        off = text_off + rel
        if struct.unpack_from("<I", buf, off)[0] == CHKFEAT_X16:
            chkfeat_offsets.append(off)

    for off in chkfeat_offsets:
        win_end = min(text_off + text_sz, off + 16 * 4)
        for p in range(off + 4, win_end, 4):
            w = struct.unpack_from("<I", buf, p)[0]
            if w in (MRS_GCSPR_EL0_X1, GCSPOPM):
                struct.pack_into("<I", buf, p, NOP)
                gcs_patched += 1
        struct.pack_into("<I", buf, off, NOP)
        gcs_patched += 1

    # 3. Final audit across entire .text section.
    remaining = []
    for rel in range(0, text_sz, 4):
        w = struct.unpack_from("<I", buf, text_off + rel)[0]
        if w in FORBIDDEN_ARMV9:
            remaining.append((rel, w, FORBIDDEN_ARMV9[w]))
    if remaining:
        details = ", ".join(f".text+0x{r:X}={n} (0x{w:08X})" for r, w, n in remaining[:12])
        raise RuntimeError(f"Forbidden ARMv9 SME/GCS instructions still present in .text: {details}")

    if sme_patched > 0 or gcs_patched > 0:
        path.write_bytes(buf)
    print(
        f"[patch_armv9_unwind_gcs] {path.name}: neutralized {sme_patched} SME stub(s) and "
        f"{gcs_patched} GCS op(s); 0 forbidden ARMv9 ops remain."
    )


def main():
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <switch-elf>", file=sys.stderr)
        sys.exit(2)
    patch_elf(Path(sys.argv[1]))


if __name__ == "__main__":
    main()
