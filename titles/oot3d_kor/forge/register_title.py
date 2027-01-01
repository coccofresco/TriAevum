#!/usr/bin/env python3
"""Adds OoT3D KOR to an unpacked TriAevum package.

The released Forge takes its revisions from recipes/oot3d.json and its modules
from recipes/precompiled-titles.json, so a package learns another revision from
data: this copies the title module and the runtime that knows its adapter into
the package and writes the records that bind them. The other titles keep their
modules and are rebound to the new runtime. Running it again replaces what it
wrote; every changed file is first kept beside itself as *.before-kor.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
from pathlib import Path

RECIPE = Path(__file__).with_name("supported_revision.json")
RECIPES = "recipes/oot3d.json"
CATALOG = "recipes/precompiled-titles.json"
SHARED_PREPARATION = ("shader_preparation", "device_pipeline_preparation", "renderer_shader_preparation")


def record(root: Path, relative: str) -> dict:
    path = root / relative
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    return {"bytes": path.stat().st_size, "path": relative, "sha256": digest}


def keep(path: Path) -> None:
    kept = path.with_name(path.name + ".before-kor")
    if path.exists() and not kept.exists():
        shutil.copy2(path, kept)


def write_json(path: Path, value: dict) -> None:
    keep(path)
    staged = path.with_name(path.name + ".new")
    staged.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    os.replace(staged, path)


def upsert(items: list, key: str, value: dict) -> None:
    items[:] = [item for item in items if item.get(key) != value[key]] + [value]


def rebind_runtime(value, runtime: dict):
    """Every record of the runtime executable, wherever a title binds it."""
    if isinstance(value, dict):
        if value.get("path") == runtime["path"] and "sha256" in value:
            return dict(runtime)
        return {key: rebind_runtime(item, runtime) for key, item in value.items()}
    if isinstance(value, list):
        return [rebind_runtime(item, runtime) for item in value]
    return value


def register(package: Path, plugin: Path, runtime: Path, translator: str, commit: str) -> dict:
    recipe = json.loads(RECIPE.read_text(encoding="utf-8"))
    recipes = json.loads((package / RECIPES).read_text(encoding="utf-8"))
    catalog = json.loads((package / CATALOG).read_text(encoding="utf-8"))
    if recipes.get("format") != "triaevum_supported_revisions_v1" or \
            catalog.get("format") != "triaevum_precompiled_titles_v1":
        raise SystemExit(f"{package} is not a TriAevum package this tool knows")

    module = f"titles/{recipe['id']}/triaevum_title_aot.dll"
    (package / module).parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(plugin, package / module)
    executable = catalog["runtime"]["path"]
    keep(package / executable)
    shutil.copy2(runtime, package / executable)

    bound = record(package, executable)
    catalog = rebind_runtime(catalog, bound)
    # The renderer's own shaders are the runtime's, not a title's, and the card
    # draws with the EUR card's programs, so the packaged guest shaders and the
    # pipelines prepared from them are its own too. The precomputed tables name
    # the EUR card's RomFS and are not bound: Forge makes this card's.
    donor = next(item for item in catalog["titles"]
                 if item["recipe"] != recipe["id"] and item.get("renderer_shader_preparation"))
    prepared = {key: donor[key] for key in SHARED_PREPARATION if donor.get(key)}
    upsert(catalog["titles"], "recipe", {
        "recipe": recipe["id"],
        "abi_version": 2,
        "target": catalog["target"],
        "build_source_commit": commit,
        "translator_identity_sha256": translator,
        "inputs": recipe["inputs"],
        "data_compatibility": recipe["data_compatibility"],
        "plugin": record(package, module),
        **prepared,
    })
    upsert(recipes["recipes"], "id", recipe)
    write_json(package / RECIPES, recipes)
    write_json(package / CATALOG, catalog)
    return {"recipe": recipe["id"], "plugin": record(package, module), "runtime": bound}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--package", type=Path, required=True, help="the unpacked package (TriAevumForge.exe's folder)")
    parser.add_argument("--plugin", type=Path, required=True, help="the built triaevum_title_aot.dll")
    parser.add_argument("--runtime", type=Path, required=True, help="the built TriAevum.exe")
    parser.add_argument("--translator-identity", required=True, help="SHA-256 naming the translator that built the plugin")
    parser.add_argument("--source-commit", required=True)
    args = parser.parse_args()
    if len(args.translator_identity) != 64 or set(args.translator_identity) - set("0123456789abcdef"):
        parser.error("--translator-identity is a lower-case SHA-256")
    print(json.dumps(register(args.package.resolve(), args.plugin, args.runtime, args.translator_identity,
                              args.source_commit), indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
