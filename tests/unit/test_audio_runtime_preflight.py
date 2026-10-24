import importlib.util
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock

ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('audio_installer',ROOT/'tools/package/install_system.py')
installer=importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class AudioRuntimePreflight(unittest.TestCase):
    def test_missing_player_is_actionable_and_never_installs_packages(self):
        with tempfile.TemporaryDirectory() as directory:
            with mock.patch.object(installer.subprocess,'run') as run:
                with self.assertRaisesRegex(ValueError,'ffmpeg|ffplay'):
                    installer.require_audio_runtime(Path('/'),Path(directory)/'missing')
                run.assert_not_called()

    def test_only_safe_executable_64bit_player_is_accepted_without_execution(self):
        with tempfile.TemporaryDirectory() as directory:
            player=Path(directory)/'ffplay'
            header=b'\x7fELF\x02\x01\x01'+bytes(9)
            header+=struct.pack('<HHIQQQIHHHHHH',2,62,1,0,0,0,0,64,0,0,0,0,0)
            player.write_bytes(header);player.chmod(0o700)
            with mock.patch.object(installer.subprocess,'run') as run:
                installer.require_audio_runtime(Path('/'),player)
                run.assert_not_called()
            player.chmod(0o777)
            with self.assertRaises(ValueError):installer.require_audio_runtime(Path('/'),player)
            player.chmod(0o700);player.write_bytes(b'#!/bin/sh\nexit 0\n')
            with self.assertRaises(ValueError):installer.require_audio_runtime(Path('/'),player)

    def test_staging_root_does_not_install_or_probe_host_audio(self):
        with mock.patch.object(installer.subprocess,'run') as run:
            installer.require_audio_runtime(Path('/staging'))
            run.assert_not_called()


if __name__=='__main__':unittest.main()
