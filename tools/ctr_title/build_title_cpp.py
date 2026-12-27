#!/usr/bin/env python3
"""Selects and generates a title's whole-AOT C++ in parallel.

The same result as select_profile_whole_aot.py --all-lowerable (empty profile
and selection) followed by generate_whole_aot_cpp.py: the lowering is the
generator's own (whole_aot_cpp), only spread over processes, because a whole
title takes minutes on one core. Output: the selection, the C++ shards and
TITLE_SOURCE_MANIFEST.json, the inventory the title CMake project verifies.

usage: build_title_cpp.py program.json code.bin output_dir
           [--selection selection.json] [--shards 256] [--jobs N]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

RUNTIME = Path(__file__).resolve().parents[1] / "oot3d/native_a32_runtime"
sys.path.insert(0, str(RUNTIME))
import whole_aot_cpp as cpp  # noqa: E402

_symbols: dict[int, str] = {}
_external: frozenset[int] = frozenset()


def _start(symbols: dict[int, str], external: frozenset[int]) -> None:
    global _symbols, _external
    _symbols, _external = symbols, external


def _lower(functions: list) -> list[tuple[int, str | None]]:
    results = []
    for function in functions:
        try:
            cpp._render_function(function, _symbols, _external)
            results.append((function.entry, None))
        except cpp.LoweringError as error:
            results.append((function.entry, str(error)))
    return results


def _shard(job) -> tuple[str, bytes]:
    name, functions, declarations = job
    return name, cpp._render_shard_source(
        functions, _symbols, _external, declarations).encode("utf-8")


def _registry(functions) -> bytes:
    return cpp._render_registry_source(functions).encode("utf-8")


def _chunks(items, count: int) -> list[list]:
    # Interleaved, so large neighbouring functions spread over the jobs.
    return [items[index::count] for index in range(count) if items[index::count]]


def select(program: dict, code: bytes, jobs: int):
    records = {int(item["entry"]): item for item in program["functions"]}
    candidates = {entry for entry, record in records.items() if record["closed_static_cfg"]}
    rejected = {entry: "open control flow" for entry in records.keys() - candidates}
    while True:
        external = sorted({
            int(call["target"]) for entry in candidates
            for call in records[entry].get("direct_calls", [])
            if int(call["target"]) not in candidates
        })
        selection = {
            "format": cpp.SELECTION_FORMAT,
            "functions": [{"entry": entry} for entry in sorted(candidates)],
            "external_functions": [{"entry": entry} for entry in external],
        }
        functions, external_entries = cpp._load_functions(program, selection, code)
        symbols = {f.entry: cpp._symbol(f.name, f.entry) for f in functions}
        failed = {}
        with ProcessPoolExecutor(jobs, initializer=_start,
                                 initargs=(symbols, external_entries)) as pool:
            for results in pool.map(_lower, _chunks(list(functions), jobs * 4)):
                failed.update({entry: error for entry, error in results if error})
        if not failed:
            break
        rejected.update(failed)
        candidates -= failed.keys()
    for item in selection["functions"]:
        item.update(name=str(records[item["entry"]]["name"]),
                    reason="whole-program closed-CFG lowering")
    for item in selection["external_functions"]:
        record = records.get(item["entry"])
        item.update(name=str(record["name"]) if record else f"sub_{item['entry']:08X}",
                    reason="ARM continuation boundary for an unselected callee")
    selection.update(performance_exclusions=[], selection_conflicts=[], closure_groups=[],
                     selection_mode="all_lowerable")
    return selection, functions, external_entries, symbols, rejected


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("program", type=Path)
    parser.add_argument("code", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--selection", type=Path)
    parser.add_argument("--shards", type=int, default=256)
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    parser.add_argument("--title", default="title")
    args = parser.parse_args()

    program = json.loads(args.program.read_text(encoding="utf-8"))
    code = args.code.read_bytes()
    if hashlib.sha256(code).hexdigest() != program["code_sha256"]:
        raise SystemExit("the program was built from another code.bin")
    selection, functions, external, symbols, rejected = select(program, code, args.jobs)
    for entry, reason in sorted(rejected.items()):
        print(f"  not translated: 0x{entry:08X} {reason}")
    if args.selection:
        args.selection.write_text(json.dumps(selection, indent=2) + "\n",
                                  encoding="utf-8", newline="\n")

    by_entry = {function.entry: function for function in functions}
    width = max(2, len(str(args.shards - 1)))
    shards = []
    for index, bucket in enumerate(cpp._shard_buckets(functions, args.shards, "stable", None)):
        members = tuple(sorted(bucket, key=lambda item: item.entry))
        named = {f.entry for f in members} | {
            target for f in members for _, target in f.direct_calls if target in by_entry}
        shards.append((f"{cpp.SHARD_PREFIX}{index:0{width}d}.cpp", members,
                       tuple(by_entry[entry] for entry in sorted(named))))
    files = {
        cpp.HEADER_NAME: cpp._render_header().encode("utf-8"),
        cpp.INTERNAL_HEADER_NAME: cpp._render_internal_header().encode("utf-8"),
    }
    with ProcessPoolExecutor(args.jobs, initializer=_start, initargs=(symbols, external)) as pool:
        registry = pool.submit(_registry, functions)
        files.update(pool.map(_shard, shards))
        files[cpp.SOURCE_NAME] = registry.result()

    args.output.mkdir(parents=True, exist_ok=True)
    for stale in args.output.glob(f"{cpp.SHARD_PREFIX}*"):
        if stale.name not in files:
            stale.unlink()
    for name, data in files.items():
        cpp._write_if_different(args.output / name, data)
    manifest = {
        "format": "triaevum_translated_title_source_v1",
        "recipe": args.title,
        "code_sha256": program["code_sha256"],
        "functions": len(functions),
        "files": {name: hashlib.sha256(data).hexdigest() for name, data in sorted(files.items())},
    }
    cpp._write_if_different(args.output / "TITLE_SOURCE_MANIFEST.json",
                            (json.dumps(manifest, indent=2) + "\n").encode("utf-8"))
    print(f"{len(functions)} functions translated, {len(rejected)} not; "
          f"{len(files)} files, {sum(map(len, files.values())) >> 20} MB in {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
