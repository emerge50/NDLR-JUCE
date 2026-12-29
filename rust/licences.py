#!/usr/bin/env python3
"""Rassemble les licences des bibliothèques incluses dans NDLR Rust pour macOS."""
import collections
import json
import pathlib
import subprocess

root = pathlib.Path(__file__).parent
command = ["cargo", "metadata", "--format-version", "1", "--locked"]
targets = ["--filter-platform", "aarch64-apple-darwin", "--filter-platform", "x86_64-apple-darwin"]
metadata = json.loads(subprocess.check_output(command + targets, cwd=root))
packages = {package["id"]: package for package in metadata["packages"]}
dependencies = {node["id"]: node["deps"] for node in metadata["resolve"]["nodes"]}

# Sans les outils de compilation et de test, absents de l'application.
included, waiting = set(), [package["id"] for package in metadata["packages"] if package["name"] == "ndlr"]
while waiting:
    current = waiting.pop()
    if current not in included:
        included.add(current)
        waiting += [d["pkg"] for d in dependencies[current] if any(kind["kind"] is None for kind in d["dep_kinds"])]

texts, listed = collections.defaultdict(list), []
for package in sorted((packages[i] for i in included if packages[i]["source"]), key=lambda p: (p["name"], p["version"])):
    name = f'{package["name"]} {package["version"]}'
    listed.append(f'{name} : {package["license"] or package["license_file"]}\n  {package["repository"] or ""}'.rstrip())
    folder = pathlib.Path(package["manifest_path"]).parent
    for file in sorted(folder.iterdir()):
        if file.is_file() and file.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE", "UNLICENSE")):
            texts[file.read_text(errors="replace").strip()].append(name)

print("NDLR Rust contient les bibliothèques suivantes.\n")
print("\n".join(listed))
for text, names in texts.items():
    print(f'\n{"=" * 80}\n{", ".join(names)}\n{"=" * 80}\n\n{text}')
