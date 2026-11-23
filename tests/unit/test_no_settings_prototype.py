#!/usr/bin/env python3
"""Guard the removal of the Qt/PropertyAux settings integration."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

for name in ("SettingsRead", "SettingsApply", "SettingsSnapshot", "W_SETTINGS_READ",
             "W_SETTINGS_APPLY", "W_SETTINGS_SNAPSHOT", "host_property", "SettingsBroker"):
    sources = [ROOT / "src/ipc/wire.h", ROOT / "src/fcitx5/protocol.h",
               ROOT / "src/fcitx5/protocol.cpp", ROOT / "src/fcitx5/async_client.cpp",
               ROOT / "src/fcitx5/engine.h", ROOT / "src/fcitx5/engine.cpp",
               ROOT / "src/worker/main.c", ROOT / "src/host/le_host.c"]
    assert not any(name in path.read_text() for path in sources), f"retired API remains: {name}"

for path in ("src/fcitx5/settings_broker.cpp", "src/fcitx5/settings_broker.h",
             "src/worker/settings.c", "src/worker/settings.h",
             "src/host/property.h", "tools/settings/qt_settings.py",
             "tools/gui/start-settings-trial.sh", "tools/docker/check-settings.sh"):
    assert not (ROOT / path).exists(), f"retired integration file remains: {path}"

config = (ROOT / "src/fcitx5/connector_config.h").read_text()
engine = (ROOT / "src/fcitx5/engine.cpp").read_text()
assert "KanaMode" not in config and "KanaKeymap" in config
assert "kanaLayout_->map" in engine and "kanaMode_" in engine
