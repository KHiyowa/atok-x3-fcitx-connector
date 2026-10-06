#!/usr/bin/env python3
"""Run the diagnostic in a disposable, offline, read-only container.

Uses an already-present image; never pulls images or installs the product.
32bit libraries may come from the host (legacy) or the selected image.
The runtime copy holds base server libraries overlaid with up2 core/de.
"""
import pathlib
import subprocess
import sys
import argparse
from external_paths import assets, runtime, outside, test_image, test_library_mounts

parser = argparse.ArgumentParser()
parser.add_argument("mode", nargs="?", default="lazy")
parser.add_argument("--keys", help="comma-separated key, AUX selection/navigation, TYPE:romaji, RESET and focus tokens; see README")
parser.add_argument("--word", help="lowercase ASCII romaji input; default nihongo")
parser.add_argument("--exit-style", choices=("normal", "quick"))
parser.add_argument("--trace-loader", action="store_true")
parser.add_argument("--trace-engine", action="store_true")
parser.add_argument("--lookup-bridge", action="store_true", help="experimental IsShowing includes standard lookup flag; not a production fix")
parser.add_argument("--select-ex", action="store_true", help="experimental selection operation 0x336 -> 0x338")
parser.add_argument("--aux-identity", action="store_true", help="minimal BasicAux registration, not a full GUI handshake")
parser.add_argument("--aux-handshake", help="diagnostic comma-separated basic,generic,list,negotiate0,negotiate1 steps, in order")
parser.add_argument("--aux-visible-only", action="store_true", help="reject AUX selection unless a lookup-show notification was received")
parser.add_argument("--guard-dlclose", action="store_true")
parser.add_argument("--abort-at", choices=("commit-callback", "after-keys", "after-desktop-close"))
parser.add_argument("--property-section")
parser.add_argument("--property-key")
parser.add_argument("--property-value", help="omit for read-only Property Get diagnostic")
parser.add_argument("--store", help="persistent test store name (never a real user-data path)")
parser.add_argument("--tag", help="log name; defaults to mode")
options = parser.parse_args()
if options.aux_handshake and any(step not in {"basic", "generic", "list", "negotiate0", "negotiate1"} for step in options.aux_handshake.split(",")):
    parser.error("unsupported --aux-handshake step")
if options.aux_visible_only and not (options.aux_identity or options.aux_handshake):
    parser.error("--aux-visible-only requires --aux-identity or --aux-handshake")
if options.word is not None and (not options.word or any(c not in "abcdefghijklmnopqrstuvwxyz" for c in options.word)):
    parser.error("word must contain lowercase ASCII letters only")

workspace = pathlib.Path(__file__).resolve().parents[2]
probe = workspace / "tools/probe"
external = assets()
runtime_dir = runtime()
mode = options.mode
if mode not in ("lazy", "now", "open", "close", "desktop", "session", "property", "convert", "convert-basic", "convert-select", "convert-cycle", "convert-two"):
    raise SystemExit("usage: run_probe.py lazy|now|open|close|desktop|session|convert|convert-basic|convert-select|convert-cycle|convert-two")
command = [
    "docker", "run", "--rm", "--init", "--pull=never", "--network=none", "--read-only",
    "--cap-drop=ALL", "--security-opt=no-new-privileges", "--pids-limit=32",
    "--memory=256m", "--user=1000:1000", "--ulimit=core=0", "--ulimit=cpu=15",
    "--tmpfs=/tmp:rw,nosuid,nodev,size=16m", "--env=HOME=/tmp",
    "--mount", f"type=bind,source={workspace},target=/work,readonly",
    "--mount", f"type=bind,source={external / 'root'},target=/product,readonly",
    "--mount", f"type=bind,source={external / 'root/opt/atokx3'},target=/opt/atokx3,readonly",
    "--mount", f"type=bind,source={runtime_dir},target=/opt/atokx3/lib/server,readonly",
    "--mount", f"type=bind,source={external / 'root/etc/opt/atokx3'},target=/etc/opt/atokx3,readonly",
    "--mount", f"type=bind,source={probe / 'passwd'},target=/etc/passwd,readonly",
]
command += test_library_mounts()
for name, value in {
    "PROBE_KEYS": options.keys, "PROBE_EXIT_STYLE": options.exit_style,
    "PROBE_PROPERTY_SECTION": options.property_section,
    "PROBE_PROPERTY_KEY": options.property_key,
    "PROBE_PROPERTY_VALUE": options.property_value,
    "PROBE_WORD": options.word,
    "PROBE_TRACE_LOADER": "1" if options.trace_loader or options.guard_dlclose else None,
    "PROBE_GUARD_DLCLOSE": "1" if options.guard_dlclose else None,
    "PROBE_TRACE_ENGINE": "1" if options.trace_engine else None,
    "PROBE_LOOKUP_BRIDGE": "1" if options.lookup_bridge else None,
    "PROBE_SELECT_EX": "1" if options.select_ex else None,
    "PROBE_AUX_IDENTITY": "1" if options.aux_identity else None,
    "PROBE_AUX_HANDSHAKE": options.aux_handshake,
    "PROBE_AUX_VISIBLE_ONLY": "1" if options.aux_visible_only else None,
    "PROBE_ABORT_AT": options.abort_at,
}.items():
    if value is not None: command.extend(["--env", f"{name}={value}"])
if options.store:
    if not options.store.replace("-", "").replace("_", "").isalnum():
        raise SystemExit("store must be a simple alphanumeric name")
    store = outside(external / "connector-stores" / options.store)
    store.mkdir(parents=True, exist_ok=True)
    command.extend(["--mount", f"type=bind,source={store},target=/var/lib/iiim/le/atokx3"])
else:
    command.append("--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000")
tag = options.tag or mode
if not tag.replace("-", "").replace("_", "").isalnum():
    raise SystemExit("tag must be a simple alphanumeric name")
command += [
    "--entrypoint=/lib32/ld-linux.so.2", test_image(),
    "--library-path", "/lib32:/usr/lib32:/opt/atokx3/lib/server",
    "/work/build/probe/le_probe",
    "/product/usr/lib/iiim/le/atokx3/atokx3.so",
    "now" if mode == "now" else "lazy",
]
if mode not in ("lazy", "now"):
    command.append(mode)
result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        text=True, timeout=30)
output = result.stdout + f"\nexit_status={result.returncode}\n"
(probe / f"{tag}.log").write_text(output)
print(f"Full log: {probe / (tag + '.log')}")
for line in output.splitlines():
    if not line.startswith(("fop_open", "fopc_create", "nsc_get_function", "GetIfInfo")):
        print(line)
raise SystemExit(result.returncode)
