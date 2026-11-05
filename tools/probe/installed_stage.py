"""Shared installed-runtime staging command for installed acceptance runners."""
from pathlib import Path

from installed_container import run_in_controller


def stage_runtime(controller_image, mounts, external, stage, paths, addon, worker, bridge,
                  *, repository_root):
    """Run the shared stage CLI without taking ownership of runner state."""
    repository_root = Path(repository_root)
    argv = [
        'python3', str(repository_root / 'tools/package/stage_runtime.py'), str(external), str(stage),
        '--addon', str(addon), '--worker', str(worker),
        '--fcitx-addon-dir', paths['FCITX_ADDON_DIR'],
        '--fcitx-data-dir', paths['FCITX_DATA_DIR'],
        '--lib-dir', paths['LIBDIR'], '--data-dir', paths['DATADIR'], '--with-gtk2',
        '--propertyaux-bridge', str(bridge),
    ]
    return run_in_controller(controller_image, mounts, argv)
