.PHONY: test probe check-probe audit worker check-ipc
test:
	sh tests/unit/test_adapter.sh
	sh tests/unit/test_wire.sh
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
