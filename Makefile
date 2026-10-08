.PHONY: test probe check-probe audit worker check-ipc fcitx5 check-fcitx5
test:
	sh tests/unit/test_adapter.sh
	sh tests/unit/test_wire.sh
	python3 tests/unit/test_no_settings_prototype.py
probe:
	sh tools/probe/build_probe.sh
check-probe:
	python3 tools/probe/check_selection.py
	python3 tools/probe/check_aux_handshake.py
	python3 tools/probe/check_repeated_selection.py
	python3 tools/probe/check_two_sessions.py
audit:
	python3 tools/audit_repository.py
worker:
	sh tools/build_worker.sh
check-ipc:
	python3 tests/ipc/check_worker.py
	python3 tests/ipc/check_selection.py
	python3 tests/ipc/check_internal_escape.py
fcitx5:
	cmake -S . -B build/fcitx5 -DCMAKE_BUILD_TYPE=Debug
	cmake --build build/fcitx5 -j2
check-fcitx5: fcitx5
	ctest --test-dir build/fcitx5 --output-on-failure
