"""Shared hardened controller-container helpers for installed probes."""
import json
import os
import subprocess
import uuid
from pathlib import Path

from installed_evidence import read_text

CONTROLLER_IMAGE_ENV = 'ATOK_INSTALLED_GTK2_CONTROLLER_IMAGE'
CONTROLLER_IMAGE_DEFAULT = 'atok-x3-test:bookworm'


def _covered_target(target, targets):
    return any(target == existing or target.startswith(existing.rstrip('/') + '/')
               for existing in targets)


def controller_mounts(entries):
    """Deduplicated absolute bind mounts, each visible at its own host path."""
    mounts, targets = [], []
    for source, readonly in entries:
        target = str(Path(source).expanduser().resolve())
        if _covered_target(target, targets):
            continue
        mounts.append((target, target, readonly))
        targets.append(target)
    return mounts


def run_in_controller(image, mounts, command, timeout=600):
    """Run a command in a hardened, network-less controller container."""
    name = 'atok-installed-controller-' + uuid.uuid4().hex[:10]
    argv = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
            '--network=none', '--user=1000:1000', '--read-only', '--cap-drop=ALL',
            '--security-opt=no-new-privileges', '--pids-limit=256', '--memory=2g',
            '--tmpfs=/tmp:rw,exec,nosuid,nodev,size=512m,uid=1000,gid=1000',
            '--tmpfs=/run:rw,exec,nosuid,nodev,size=64m,uid=1000,gid=1000,mode=700',
            '--env=PYTHONDONTWRITEBYTECODE=1', '--env=HOME=/tmp', '--env=LANG=C.UTF-8']
    for source, target, readonly in mounts:
        argv += ['--mount', f'type=bind,source={source},target={target}'
                            + (',readonly' if readonly else '')]
    argv += [image] + [str(item) for item in command]
    result = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"controller command failed ({result.returncode}): "
                           f"{' '.join(map(str, command))}\n{result.stdout[-4000:]}")
    return result.stdout


def parse_install_paths(path):
    values = {}
    for line in Path(path).read_text(encoding='utf-8').splitlines():
        key, separator, value = line.partition('=')
        if not separator or key not in {'FCITX_ADDON_DIR', 'FCITX_DATA_DIR', 'LIBDIR', 'DATADIR'}:
            raise RuntimeError(f'invalid install-path line: {line!r}')
        values[key] = value
    if values.keys() != {'FCITX_ADDON_DIR', 'FCITX_DATA_DIR', 'LIBDIR', 'DATADIR'}:
        raise RuntimeError('install-path metadata must define exactly the four keys')
    return values


def docker_exec(name, command, env=None, check=True, detach=False, timeout=120):
    argv = ['docker', 'exec']
    if detach:
        argv.append('-d')
    for key, value in (env or {}).items():
        argv += ['-e', f'{key}={value}']
    argv += [name] + list(command)
    if detach:
        return subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=timeout)
    result = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=timeout)
    if check and result.returncode:
        raise RuntimeError(f"docker exec failed ({result.returncode}): {' '.join(command)}\n{result.stdout[-3000:]}")
    return result


def desktop_env(private=None):
    env = {
        'DISPLAY': ':99', 'XAUTHORITY': '/run/atok/Xauthority',
        'HOME': '/home/probe', 'XDG_CONFIG_HOME': '/home/probe/.config',
        'XDG_CACHE_HOME': '/home/probe/.cache', 'XDG_DATA_HOME': '/home/probe/.local/share',
        'XDG_DATA_DIRS': '/usr/local/share:/usr/share',
        'XDG_RUNTIME_DIR': '/run/atok',
        'FCITX_CONFIG_HOME': '/home/probe/.config/fcitx5',
        'GTK_IM_MODULE': 'xim', 'XMODIFIERS': '@im=fcitx',
    }
    address = read_text(private / 'dbus.address').strip() if private else ''
    if address:
        env['DBUS_SESSION_BUS_ADDRESS'] = address
    return env


def record_container_isolation(container, summary, repository_root):
    result = subprocess.run(['docker', 'inspect', container], check=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=15)
    inspected = json.loads(result.stdout)[0]
    host = inspected.get('HostConfig', {})
    mounts = inspected.get('Mounts', [])
    summary['network_none'] = host.get('NetworkMode') == 'none'
    products = [mount for mount in mounts if mount.get('Destination') in
                ('/opt/atokx3', '/etc/opt/atokx3', '/usr/lib/iiim/le/atokx3')]
    summary['product_readonly'] = len(products) == 3 and all(not m.get('RW', True) for m in products)
    sources = [Path(m.get('Source', '')).resolve() for m in mounts if m.get('Source')]
    repository_root = Path(repository_root).resolve()
    summary['runtime_source_repo_visible'] = any(
        source == repository_root or repository_root in source.parents or source in repository_root.parents
        for source in sources)
    home = Path.home().resolve()
    summary['host_home_used'] = any(source == home or home in source.parents for source in sources)
    destinations = {m.get('Destination') for m in mounts}
    config_env = inspected.get('Config', {}).get('Env', [])
    display_values = [item.partition('=')[2] for item in config_env if item.startswith('DISPLAY=')]
    summary['host_display_used'] = (any(path in destinations for path in
                                       ('/tmp/.X11-unix', '/run/user/' + str(os.getuid())))
                                    or any(value not in ('', ':99') for value in display_values))
    summary['container_inspect'] = {
        'network_mode': host.get('NetworkMode'),
        'mounts': [{'source': m.get('Source'), 'destination': m.get('Destination'), 'rw': m.get('RW')}
                   for m in mounts],
        'container_env': config_env,
    }
