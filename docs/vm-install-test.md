# Current-main validation and future VM-test gate

## Current status

The current source has an input-worker port and existing Fcitx/GTK2/DicUT trial tooling. GTK2 and
DicUT clients are available only through their explicitly isolated fresh-trial paths; they are not
part of the installer package and this does not establish that the packaged input worker is ready.
Native startup/store integration and CMake install-path metadata generation have passed container
checks. The native supervisor also passed real-LE CREATE/FOCUS/KEY/STOP in a fresh disposable store.
The Fcitx Engine native-startup tests use a mock worker; installed-desktop GUI behavior is untested.
Therefore there is no approved VM or system-install procedure yet. Do not run the installer against
`/`, a VM root, or a user's system, and do not infer readiness from synthetic tests or old logs.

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
5. The proposed check distinguishes the normal input worker from GTK2 PropertyAux/DicUT GUI trials.
   Those GTK2 clients remain separate fresh-trial-only tests and cannot be used as evidence that the
   installer or normal input path works.

## Rollback requirements for a future approved VM test

Prefer reverting the disposable VM snapshot. If file-level uninstall is explicitly approved, first
run the installer's dry-run against that VM's isolated root and review every manifest-owned path.
The installer must refuse removal if a file's hash, inode, mode, or path changed; do not bypass that
refusal and never recursively remove directories. Preserve user data, Fcitx profiles, `/var/run`,
and unrelated files. After rollback, compare the VM to its pre-test snapshot and report any
unexplained difference. Until the prerequisites and explicit approval are met, perform no VM or
system-root operation.
