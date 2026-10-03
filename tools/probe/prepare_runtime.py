#!/usr/bin/env python3
"""Copy only server libraries into an external runtime; never into the repository."""
import hashlib
import shutil
from external_paths import assets, runtime, REPOSITORY

external = assets()
target = runtime()
for product in (external / "root", external / "update"):
    product = product.resolve()
    if target == product or product in target.parents or target in product.parents:
        raise SystemExit(f"Runtime must not overlap the original product tree: {target}")
selected = {p.name: p for p in (external / "root/opt/atokx3/lib/server").glob("*.so")}
if not selected:
    raise SystemExit("Base ATOK server libraries not found in external tree")
for name in ("atokx3core.so", "atokx3de.so"):
    selected[name] = external / "update/opt/atokx3/lib/server" / name
for source in selected.values():
    if not source.is_file():
        raise SystemExit(f"Missing external library: {source}")
target.mkdir(parents=True, exist_ok=True)
manifest = []
for name, source in sorted(selected.items()):
    destination = target / name
    # Existing symlinks must not send the copy into the repository or product tree.
    if destination.is_symlink():
        raise SystemExit(f"Refusing runtime symlink: {destination}")
    shutil.copy2(source, destination)
    manifest.append(f"{hashlib.sha256(source.read_bytes()).hexdigest()}  {source.relative_to(external)}")
out = REPOSITORY / "build/probe"
out.mkdir(parents=True, exist_ok=True)
(out / "runtime-libraries.sha256").write_text("\n".join(manifest) + "\n")
print(f"External runtime prepared: {target}")
