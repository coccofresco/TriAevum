#!/usr/bin/env python3
"""Builds a function inventory of a CTR title's decompressed .code without
Ghidra, from its process manifest (build_process_manifest.py).

The A32 generators need one contiguous, disjoint, word-aligned interval per
function. Two kinds of evidence find them:

  1. control flow: recursive descent from the process entry, the static
     initializer table (self-relative words, --init-table), every followed
     B/BL target, and every word of the image that names a text address where
     a function can start and decodes as one;
  2. layout: armcc places functions back to back, each followed by its
     literal pool. A stretch no control flow reached that begins right after a
     finished function or pool and decodes as A32 up to a return is one more
     function (virtual methods and callbacks named only through tables this
     tool does not understand).

Switch dispatches (add pc, pc, rX, lsl #2 and ldr pc, [pc, rX, lsl #2]) are
followed through the bound of the compare before them. Pool words named by
PC-relative loads are data and are never decoded.

The output has the columns ghidra_inventory.py writes; the `evidence` column
says which rule found each entry.

usage: linear_inventory.py code.bin process-manifest.json output.csv
           [--prefix NAME] [--profile NAME] [--init-table 0xSTART 0xEND]
"""

from __future__ import annotations

import argparse
import bisect
import csv
import json
import struct
import sys
from collections import Counter, deque
from pathlib import Path

from capstone import CS_ARCH_ARM, CS_MODE_ARM, Cs

FIELDS = (
    "profile,entry,end,size,name,namespace,memory_block,is_thunk,thunk_target,"
    "parameter_count,calling_convention,return_type,caller_count,callers,"
    "callee_count,callees,global_ref_count,global_refs,string_count,strings,"
    "module,logical_file,owner,original_source,maintained_name,maintained_kind,"
    "maintained_confidence,maintained_source_file,maintained_notes,confidence,"
    "evidence,status"
).split(",")
MAX_PROBE = 4096
# armcc pads between a literal pool and the next function with one of these.
NOPS = (0xE1A00000, 0xE320F000)  # mov r0, r0; nop


def sign24(word: int) -> int:
    value = word & 0xFFFFFF
    return (value - 0x1000000 if value & 0x800000 else value) * 4


class Scanner:
    def __init__(self, code: bytes, base: int, text_size: int):
        self.code = code
        self.base = base
        self.end = base + text_size
        self.words = struct.unpack(f"<{len(code) // 4}I", code[: len(code) // 4 * 4])
        self.decoder = Cs(CS_ARCH_ARM, CS_MODE_ARM)
        self.valid: dict[int, bool] = {}
        self.visited: set[int] = set()
        self.pool: set[int] = set()
        self.entries: dict[int, str] = {}
        self.queue: deque[int] = deque()

    def word(self, address: int) -> int:
        return self.words[(address - self.base) >> 2]

    def in_text(self, address: int) -> bool:
        return self.base <= address < self.end and address % 4 == 0

    def decodes(self, address: int) -> bool:
        word = self.word(address)
        known = self.valid.get(word)
        if known is None:
            known = word >> 28 != 15 or word >> 24 in (0xF5, 0xFA, 0xFB)
            if known:
                offset = address - self.base
                known = next(
                    self.decoder.disasm_lite(self.code[offset:offset + 4], address), None
                ) is not None
            self.valid[word] = known
        return known

    def add(self, address: int, evidence: str) -> None:
        if self.in_text(address) and address not in self.entries:
            self.entries[address] = evidence
            self.queue.append(address)

    # (fallthrough, branch targets, call target, pool words) of one instruction.
    def flow(self, pc: int):
        word = self.word(pc)
        always = word >> 28 == 14
        pool: list[int] = []
        if word & 0x0F7F0000 == 0x051F0000:  # ldr rd, [pc, #imm]
            offset = word & 0xFFF
            pool.append(pc + 8 + (offset if word & (1 << 23) else -offset))
            if (word >> 12) & 15 == 15:
                return not always, (), None, pool
        elif word & 0x0F3F0E00 == 0x0D1F0A00:  # vldr s/d, [pc, #imm]
            offset = (word & 0xFF) * 4
            at = pc + 8 + (offset if word & (1 << 23) else -offset)
            pool.append(at)
            if word & 0x100:
                pool.append(at + 4)
        elif word & 0x0E5F0090 == 0x005F0090 and word & 0x60:  # ldrh/ldrsb/ldrd pc
            offset = ((word >> 4) & 0xF0) | (word & 15)
            pool.append((pc + 8 + (offset if word & (1 << 23) else -offset)) & ~3)
        kind = (word >> 24) & 15
        if word >> 28 != 15:
            if kind == 10:
                return not always, (pc + 8 + sign24(word),), None, pool
            if kind == 11:
                return True, (), pc + 8 + sign24(word), pool
            if word & 0x0FFFFFF0 == 0x012FFF10:  # bx
                return not always, (), None, pool
            if word & 0x0FFFFFF0 == 0x079FF100 or word & 0x0FFFFFF0 == 0x008FF100:
                return True, tuple(self.switch(pc, word, pool)), None, pool
            if word & 0x0E108000 == 0x08108000:  # ldm {.., pc}
                return not always, (), None, pool
            media = word & 0x0E000010 == 0x06000010  # smmul and others: Ra = 15
            if word & 0x0C10F000 == 0x0410F000 and not media:  # ldr pc
                return not always, (), None, pool
            # ALU writing pc. Opcodes 10xx are compares, or with S clear the
            # miscellaneous space (blx rX, msr, clz, hints), which falls through.
            if kind < 4 and word & 0xF000 == 0xF000 and word & 0x01800000 != 0x01000000 \
                    and word & 0x0E000090 != 0x00000090:
                return not always, (), None, pool
        return True, (), None, pool

    def switch(self, pc: int, word: int, pool: list[int]):
        index = word & 15
        table = word & 0x0FFFFFF0 == 0x079FF100
        for back in range(pc - 4, pc - 24, -4):
            if back < self.base:
                return
            compare = self.word(back)
            if compare & 0x0FF0F000 == 0x03500000 and (compare >> 16) & 15 == index:
                rotate = (compare >> 8 & 15) * 2
                value = compare & 0xFF
                bound = ((value >> rotate) | (value << (32 - rotate))) & 0xFFFFFFFF
                condition = word >> 28
                count = bound + 1 if condition in (9, 13) else bound
                break
        else:
            return
        if count > 1024:
            return
        for case in range(count):
            slot = pc + 8 + 4 * case
            if not self.in_text(slot):
                return
            if table:
                pool.append(slot)
                target = self.word(slot)
                if self.in_text(target):
                    yield target
            else:
                yield slot

    # A function's control flow, bounded by nothing: unknown words end a path.
    def descend(self) -> None:
        while self.queue:
            pending = [self.queue.popleft()]
            while pending:
                pc = pending.pop()
                while self.in_text(pc) and pc not in self.visited and pc not in self.pool:
                    if not self.decodes(pc):
                        break
                    self.visited.add(pc)
                    falls, targets, call, pool = self.flow(pc)
                    self.pool.update(pool)
                    pending.extend(targets)
                    if call is not None:
                        self.add(call, "direct_call")
                    if not falls:
                        break
                    pc += 4

    # Decodes as a function: valid A32 along the fallthrough path to a return
    # or an unconditional branch, not running into known data.
    def probe(self, start: int) -> bool:
        first = self.word(start)
        # Compiled functions open with an unconditional instruction; tables of
        # small numbers or text addresses decode as conditional ones.
        if first >> 28 != 14:
            return False
        pc = start
        conditional = 0
        for _ in range(MAX_PROBE):
            if not self.in_text(pc) or pc in self.pool or not self.decodes(pc):
                return False
            if pc in self.visited:
                return pc != start
            word = self.word(pc)
            if word >> 28 < 14 and (word >> 24) & 15 not in (10, 11):
                conditional += 1
                if conditional > 6 and conditional * 2 > (pc - start) // 4 + 1:
                    return False
            falls, targets, call, _ = self.flow(pc)
            if any(not self.in_text(target) for target in targets):
                return False
            if call is not None and not self.in_text(call):
                return False
            if not falls:
                return True
            pc += 4
        return False

    def boundary(self, address: int) -> bool:
        """After a finished path, a pool word or padding."""
        if address == self.base:
            return True
        before = address - 4
        if before in self.pool:
            return True
        if before in self.visited:
            return not self.flow(before)[0]
        if self.word(before) in NOPS:
            return self.boundary(before)
        return self.word(before) == 0 or not self.decodes(before)

    def pointers(self) -> int:
        found = 0
        for index, word in enumerate(self.words):
            if not self.in_text(word) or word in self.visited or word in self.pool:
                continue
            at = self.base + index * 4
            if at < self.end and at in self.visited:
                continue
            if self.boundary(word) and self.probe(word):
                self.add(word, f"data_pointer:0x{at:08X}")
                found += 1
        self.descend()
        return found

    def gaps(self) -> int:
        found = 0
        address = self.base
        while address < self.end:
            if address in self.visited or address in self.pool:
                address += 4
                continue
            # A padding instruction starts a function only when control flow or a
            # pointer names it; a callback's pointer names the one after it.
            if self.word(address) not in NOPS and self.boundary(address) and self.probe(address):
                self.add(address, "layout_gap")
                self.descend()
                found += 1
            address += 4
        return found


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("code", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--prefix", default="title")
    parser.add_argument("--profile", default="rev0")
    parser.add_argument("--init-table", nargs=2, type=lambda text: int(text, 0),
                        metavar=("START", "END"))
    args = parser.parse_args()

    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    text = next(s for s in manifest["process"]["segments"] if s["name"] == "text")
    base = text["address"]
    scanner = Scanner(args.code.read_bytes(), base, text["declared_code_size"] & ~3)
    scanner.add(manifest["process"]["entrypoint"], "process_entry")
    if args.init_table:
        for address in range(args.init_table[0], args.init_table[1], 4):
            target = (scanner.word(address) + address) & 0xFFFFFFFF
            if scanner.in_text(target):
                scanner.add(target, "static_initializer")
    scanner.descend()
    print(f"control flow: {len(scanner.entries)} entries, {len(scanner.visited)} instructions")
    while True:
        by_pointer = scanner.pointers()
        by_layout = scanner.gaps()
        print(f"  +{by_pointer} data pointers, +{by_layout} layout gaps")
        if not by_pointer and not by_layout:
            break

    starts = sorted(scanner.entries)
    code_words = sorted(scanner.visited | {p for p in scanner.pool if base <= p < scanner.end})
    rows = []
    owned = 0
    for index, entry in enumerate(starts):
        limit = starts[index + 1] if index + 1 < len(starts) else scanner.end
        last = code_words[bisect.bisect_left(code_words, limit) - 1]
        end = last + 4
        owned += end - entry
        name = f"{args.prefix}_fun_{entry:08X}"
        row = dict.fromkeys(FIELDS, "")
        row.update(profile=args.profile, entry=f"0x{entry:08X}", end=f"0x{end - 1:08X}",
                   size=end - entry, name=name, namespace="Global",
                   memory_block=f"{args.prefix}_text", is_thunk="false", parameter_count=0,
                   calling_convention="unknown", return_type="undefined", confidence="auto",
                   evidence=scanner.entries[entry], status="linear_inventory")
        rows.append(row)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as target:
        writer = csv.DictWriter(target, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    kinds = Counter(evidence.split(":")[0] for evidence in scanner.entries.values())
    size = scanner.end - base
    print(f"{len(rows)} functions {dict(kinds)}; {owned / size:.1%} of text in intervals, "
          f"{len(scanner.visited) * 4 / size:.1%} decoded, "
          f"{len(scanner.pool) * 4 / size:.1%} pool")
    return 0


if __name__ == "__main__":
    sys.exit(main())
