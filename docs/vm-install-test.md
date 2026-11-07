# Current-main validation and future VM-test gate

## Current status

The current source has an input-worker port and Fcitx/GTK2/DicUT trial tooling. The GTK2 PropertyAux
settings GUI can now be selected into the package with `--with-gtk2 --propertyaux-bridge DIR` (see
"GTK2 PropertyAux package contract" below); this is opt-in staging, not a claim that an installed
desktop GUI works. As of 2026-10-19 the same package also includes DicUTAux, and the installed
addon registers a dictionary action using the independent native DicUT role (wire type 16,
explicit worker `--native-dicut`). The legacy fresh-trial route remains separate.
Native startup/store integration and CMake install-path metadata generation have passed container
checks. The native supervisor also passed real-LE CREATE/FOCUS/KEY/STOP in a fresh disposable store.
Real installed-package GUI integration (installed launcher, native-store settings role, genuine GUI
Save) now passes inside a disposable container image (see "Reproduction" and the container
real-install section below): the genuine GTK2 PropertyAux settings GUI is driven over a private
Xvfb by XTest events, saves a mode change, and the persisted mode is read back independently by the
ordinary input session. That is a container-only check, not native Wayland/KWin, a real desktop, an
existing user home, or every settings item. A separate installed-DicUT container check now covers
registration, listing, conversion and listing again on a genuinely new worker using the same
private store. The final strict acceptance also returns to the original application without
recreating its process or window, checks input after context destruction and >10s idle, and
observes actual product exit status 1 and worker status 0. Earlier runs that recreated the
ordinary client do not prove that return path. The Fcitx
Engine native-startup tests use a mock worker. The installed addon now selects native mode
automatically once it safely detects the installed worker plus LE module (no
desktop-environment edit is required); an explicit
`ATOK_FCITX_ENABLE_NATIVE=1` still forces it, `=0` disables it, and an explicit isolated worker
socket takes priority. Registering the installed settings GUI additionally requires a safely
detected launcher and interpreter. The user explicitly authorized the reported VM installation
on 2026-10-18; see `vm-feedback-20261018.md` and `evidence/REPORT.md`. That authorization is not
permission for a new installation in this development environment. Do not run the
installer against a host `/`, a VM root, or a user's system without new explicit approval, and do not infer readiness from
synthetic tests or old logs. A disposable container image is not a host or VM; the separately
authorized container real-install check is described in the contract section below.

The former proposal is preserved as historical context in
[`vm-install-test-historical-20261006.md`](vm-install-test-historical-20261006.md). It describes an
older Qt settings window and earlier worker behavior; none of those steps or expectations apply to
current main.

## Checks permitted before any VM/runtime operation

Only source/container checks are currently in scope:

```sh
sh tools/docker/check-install.sh
git diff --check
```

Product-asset staging passed with a separately prepared, read-only external asset tree. It is not
permission to install the product on the host. All install/uninstall CLI tests must use synthetic payloads and a
disposable `--root` below `/tmp/opencode`. Do not introduce product binaries, dictionaries, archives,
configuration, or IIIMF source into the repository. Do not alter host packages, Fcitx profiles,
environment, autostart, or input-method selection.

## Preconditions for proposing a later VM test

Before asking for or performing a VM test, all of the following must be demonstrated and reviewed:

1. Native worker/store integration is complete and tests pass against the current CMake worker and
   addon outputs; normal input is not represented as ready before this point.
2. CMake generates `build/fcitx5/atokx3-install-paths.txt` with the four unique absolute install
   directories. Installer staging consumes those exact paths (including multiarch `LIBDIR` and
   `FCITX_ADDON_DIR`) rather than assuming `/usr/lib/fcitx5`.
3. Synthetic stage and isolated-root install/uninstall tests pass in the approved Docker image,
   including manifest/inode/hash checks, rollback, symlink refusal, preservation, and conflict cases.
4. A reviewer approves the exact disposable VM snapshot, external asset paths, intended commands,
   network/product mount/store isolation, and a rollback plan. No package-manager or host-system
   changes are implicit in that approval.
5. The proposed check distinguishes the normal input worker from the GTK2 PropertyAux settings GUI
   and from DicUT. The GTK2 PropertyAux GUI is now an installable artifact gated by `--with-gtk2`,
   so it must be staged and exercised through the installed launcher rather than the fresh-trial
    script. Installed DicUT must likewise use `atokx3-tool.py --tool dicut` and the explicit
    native dictionary role; a successful fresh-trial DicUT run is not evidence for this installed path.

## Rollback requirements for a future approved VM test

Prefer reverting the disposable VM snapshot. If file-level uninstall is explicitly approved, first
run the installer's dry-run against that VM's isolated root and review every manifest-owned path.
The installer must refuse removal if a file's hash, inode, mode, or path changed; do not bypass that
refusal and never recursively remove directories. Preserve user data, Fcitx profiles, `/var/run`,
and unrelated files. After rollback, compare the VM to its pre-test snapshot and report any
unexplained difference. Until the prerequisites and explicit approval are met, perform no VM or
system-root operation.

## GTK2 PropertyAux package contract (2026-10-16)

The current system-bundle assembly requires `--with-gtk2` and an externally
prepared bridge directory. Product assets remain external and read-only. Build
the addon, native worker, and PropertyAux bridge in the pinned offline Docker
images:

```sh
sh tools/package/build-installer-bundle.sh
```

System-bundle assembly stages the external product help tree only under
`/usr/share/doc/atokx3`, alongside `atokx3-help-opener`; it does not create or
modify `/opt/atokx3/doc`.
The Help menu opens `/usr/share/doc/atokx3/help/main.html` through the user
session's `xdg-open`; it does not alter the ATOK Help-browser setting or the
settings screen's Help button. The public location is intended for confined
browsers such as Firefox snap, but actual VM access still requires verification.
For a standalone stage invocation, pass
`--with-help` explicitly to `tools/package/stage_runtime.py`. The product HTML
and related files must remain in the external read-only assets tree; do not
copy them into the repository. The stage/install manifests own each copied
file, and installation refuses existing paths or symlinks rather than
overwriting them.

This extracts the IIIMF archive inside the isolated container into fresh
temporary storage and produces `build/worker/atok-worker`, `build/fcitx5/atokx3.so`,
and the bridge output `build/installer-propertyaux/` with `propertyaux-launcher`,
`libiiimcf.so.3`, and `libiiimp.so.1`. Only those three bridge files are selected
for staging. Do not distribute the bridge until the licenses for all external
dependencies, including legacy PangoX, are cleared.

Plan the assembled package first; a dry run writes nothing. The default
`--assets-root` is the repository's parent, which must contain the external
`ATOKX3/` and `atokx3up2/` trees; pass `--assets-root DIR` when they live
elsewhere:

```sh
python3 tools/package/install_system.py --assets-root "<external parent>" \
    --with-gtk2 --propertyaux-bridge build/installer-propertyaux
```

Review the dry-run plan and the dependency preflight, then add `--apply` only
after explicit user approval (installing onto `/` also requires root). Never run
`--apply` against a host or VM root without that approval. Remove only through
the matching installer:

```sh
python3 tools/package/install_system.py --uninstall --apply
```

Staging copies the vendor `lib/client` tree (including `PropertyAux` and `DicUTAux`) and installs
a standalone GTK2 tool (`atokx3-tool.py`) plus `installed-gui.json`, the three
bridge files under `.../atokx3/gtk2/`, and a private per-user home. The installer
never installs host packages and never alters Fcitx, Wayland, X11, or user
configuration.

### Dependencies are not satisfied by the OS packages alone

A complete install still needs the target distribution's 32-bit multiarch
runtime: the 32-bit ELF loader (`/lib/ld-linux.so.2`) and GTK2/X11/GObject/GLib/
Pango sonames such as `libgtk-x11-2.0.so.0`, `libgdk-x11-2.0.so.0`,
`libX11.so.6`, `libpango-1.0.so.0`, `libgobject-2.0.so.0`, and
`libglib-2.0.so.0`. On Ubuntu 26.04 (resolute) those come from the distribution's
i386 packages, but the legacy `libpangox-1.0.so.0` soname was removed from 26.04
and is not provided by ordinary system packages. It must be supplied by an
approved, separately licensed runtime at a known private path (for example a
`/legacy` prefix), registered so the dynamic linker resolves it — either through
an `ldconfig` configuration or an explicit private library path — before the
product GTK2 tool can start. `tools/package/dependency_preflight.py` inspects
`ldconfig -p` and refuses, writing no files, when the 32-bit loader or any
required soname (including legacy PangoX) is missing; it installs no packages
and never runs `ldd` as root on arbitrary product binaries. A "prepared runtime"
is not a substitute for naming each required soname and where the approved copy
is registered: if the legacy library is absent the installation is incomplete and
the preflight refuses instead of producing a working settings GUI.

### Container real-install check is not a host or VM install

A real, non-synthetic installed build may be exercised inside a disposable Docker
image whose root is the installation target, using the same multiarch and legacy
runtime prepared in `tools/docker/installed-gtk2/Dockerfile`. Installing to `/`
inside that throwaway container is not a host or VM install: it touches no host
packages, Fcitx profiles, Wayland/X11 sessions, user data, or system directories,
and the container is discarded afterward. That container check is authorized and
is the intended place to demonstrate the installed launcher, the native-store
settings role, genuine GUI Save, and uninstall. Its automated harness now passes:
in `/tmp/opencode/installed-gtk2-real-20261016-{11,12}` the installed launcher
opened the genuine settings GUI, a mode change was saved through the native-store
settings role, the ordinary input session read the persisted mode back, the GUI
closed with Fcitx still alive, and uninstall kept unrelated files and the private
store, ending with EXIT0 `PASS installed GTK2 settings`. This remains a throwaway
container, not a host or VM.

### Reproduction

Build the artifacts, then orchestrate the container check from the host. The host
Python only orchestrates and inspects evidence; the real stage/install/uninstall
CLI runs inside the isolated controller container, never against the host root.

```sh
sh tools/package/build-installer-bundle.sh

ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' \
  python3 tests/probe/check_installed_gtk2.py \
    --output-dir /tmp/opencode/<new-empty-dir> \
    --bridge build/installer-propertyaux \
    --ui-clicks 427,142 --ui-ok 472,507
```

`--bridge build/installer-propertyaux` is the bridge produced by the bundle
builder above; `ATOK_EXTERNAL_DIR` points at the read-only external product tree.
The `--ui-clicks`/`--ui-ok` coordinates locate the settings widgets for the
`XTest` events. They depend on the fixture and on the container's GTK font
rendering, so they are not guaranteed on a different environment: inspect
`gui-window.png` in the evidence directory and adjust the coordinates if the
clicks do not land. A passing run writes `summary.json` with
`phase: installed_gtk2_pass`; the checker asserts the genuine GUI Save, the
independent ordinary-session readback, and the uninstall retention.

No VM install, host setup, or real-home GUI trial is authorized here. Before a
manual VM trial, use a disposable snapshot, review the dry-run and dependencies,
and retain the exact stage/manifest. Roll back only through the matching
installer's reviewed `--uninstall --apply`; changed files make uninstall refuse
before removal. The only expected in-place updates are `.dic`/`.drt`/`.dar`/`.dxp`
files directly under `/opt/atokx3/share/systemdic/`; those manifest-owned paths
are revalidated against links/special files and removed, while every other
change still refuses the whole uninstall. User dictionaries, profiles, and
unrelated files are retained.
Native Wayland/KWin and real-desktop GUI success, existing-home dictionary behavior,
every settings item, and complete
dependency preservation remain unverified.

### Installed DicUT acceptance (2026-10-19)

After the same bundle build, supply a registration fixture **outside** the repository
(the existing DicUT fixture fields are `word`, `reading`, `romaji`, `dictionary_set`,
`part_of_speech`, and `expected_segment_count`). Use a new output directory:

```sh
ATOK_EXTERNAL_DIR=/absolute/external/investigation \
  python3 tests/probe/check_installed_dicut_close.py \
    --output-dir /tmp/opencode/<new-dicut-dir> \
    --fixture /absolute/external/registration.json \
    --bridge build/installer-propertyaux
```

The strict checker covers genuine GUI XTest input and passive GTK readback,
registration/listing/conversion, return to the **same original application PID and window**,
context destruction followed by >10s idle and fresh input, a controlled Fcitx/worker restart
on the same private store, and a real dictionary listing from the new worker. It also checks
GUI close, Fcitx survival and uninstall retention. The close-chain checker additionally
clicks the actual openbox titlebar close button, waits for DicUT and its launcher to exit
and the shared lock to become available, opens/closes genuine PropertyAux, and checks
input in both the same original application and a second application. GUI input is checked separately from
literal registration-fixture filling; neither fixture injection nor pasted text proves input.

The test-only menu addon calls the real action's public `activate` API; a test wrapper forwards
the installed launcher unchanged and records its actual exit status. A passive `GTK_MODULES`
observer reads widgets but never modifies input or focus. This is not a physical tray-click test.
The GUI can exit 1 after its window closes; the runner waits for the actual process status,
not window disappearance. Inspect stderr as well: `BadDrawable` or an unexpectedly destroyed
GDK window is not proof of a normal titlebar-close path. `xdotool windowclose` is not a
substitute for the WM button. The installed DicUT-only bridge lets a genuine close request
return from hide to the product's own post-main cleanup; it never kills the process or releases
the launcher's lock. PropertyAux and non-installed opt-out launches are not changed.
It never expects automatic recovery after a worker crash. Each supervised spawn uses a
private `generation-XXXXXX/worker.sock`; old fixed sockets are not removed, and the runner
must not manually remove a worker socket to make the next generation start.

The fresh fixture/fonts determine the XTest hit targets. Keep failed evidence, inspect the
screenshots when adapting the fixture, and never overwrite a previous output directory.
The optional `--scratch-root` must remain under `/tmp/opencode`, matching the installer's
alternate-root safety boundary. `/var/tmp` is not supported for the install scratch; the
installer refuses it. Use a filesystem with sufficient space and preserve existing evidence
when making room. The scratch directory must also be absolute, outside the repository,
same-UID, non-symlink and not group/other writable; new directories are created `0700`.
The output directory, unlike install scratch, can be placed on another filesystem.
Use an output path without spaces: the current test-probe compile commands still have
a shell-quoting limitation. The strict close checker also rejects missing product logs
and GTK destruction errors; an exit code alone is insufficient.
Historical independent evidence is
`/tmp/opencode/vm-feedback-parent-review-20261019-01/dicut-gui-02-same-client/`;
its old close method did not prove real WM titlebar-close behaviour. See the later
close-chain evidence and corrections in `docs/evidence/REPORT.md`.
The final independent strict close-chain run is
`/var/tmp/atok-x3-vm-close-parent-20261019-06/`: real WM close of both DicUT instances
and PropertyAux, no GTK destruction errors, original/second-client input and handoff back,
idle/restart persistence, and uninstall retention all passed.
Host GUI operation, real-home dictionaries and native Wayland/XWayland desktop routes still
require separate user-operated validation; this command grants no installation permission.
