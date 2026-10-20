"""Additional fail-closed checks for the x86-64 Qt6 runtime preflight.

Synthetic ldconfig output only; ldconfig is never executed on the host here.
"""
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('detail_runtime_preflight_extra', ROOT/'tools/package/install_system.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class DetailRuntimePreflightExtra(unittest.TestCase):
    def run_preflight(self, lines, returncode=0):
        with mock.patch.object(installer.subprocess, 'run',
                               return_value=SimpleNamespace(returncode=returncode, stdout=lines)) as run:
            installer.require_detail_runtime(Path('/'))
        return run

    def complete_cache(self):
        return '\n'.join(f'{name} (libc6,x86-64) => /lib/x86_64-linux-gnu/{name}'
                         for name in installer.DETAIL_RUNTIME)

    def test_one_missing_library_is_rejected(self):
        cache = '\n'.join(f'{name} (libc6,x86-64) => /lib/x86_64-linux-gnu/{name}'
                          for name in installer.DETAIL_RUNTIME[:-1])
        with self.assertRaises(ValueError):
            self.run_preflight(cache)

    def test_non_x86_64_abi_is_rejected(self):
        cache = '\n'.join(f'{name} (libc6,aarch64) => /lib/aarch64-linux-gnu/{name}'
                          for name in installer.DETAIL_RUNTIME)
        with self.assertRaises(ValueError):
            self.run_preflight(cache)

    def test_x86_64_tag_with_32bit_path_is_rejected(self):
        cache = '\n'.join(f'{name} (libc6,x86-64) => /lib32/{name}'
                          for name in installer.DETAIL_RUNTIME)
        with self.assertRaises(ValueError):
            self.run_preflight(cache)

    def test_versioned_file_name_is_not_the_soname(self):
        cache = '\n'.join(f'{name}.6.10.2 (libc6,x86-64) => /lib/x86_64-linux-gnu/{name}.6.10.2'
                          for name in installer.DETAIL_RUNTIME)
        with self.assertRaises(ValueError):
            self.run_preflight(cache)

    def test_ldconfig_failure_is_rejected(self):
        with self.assertRaises(ValueError):
            self.run_preflight(self.complete_cache(), returncode=1)

    def test_non_system_root_never_runs_ldconfig(self):
        with mock.patch.object(installer.subprocess, 'run') as run:
            installer.require_detail_runtime(Path('/tmp/opencode/synthetic-root'))
        run.assert_not_called()


if __name__ == '__main__':
    unittest.main()
