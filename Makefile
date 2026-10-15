.PHONY: test probe check-probe audit worker check-ipc fcitx5 check-fcitx5 propertyaux check-propertyaux
test:
	sh tests/unit/test_adapter.sh
	sh tests/unit/test_wire.sh
	mkdir -p build/unit
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g tests/unit/test_aux_wire.c src/ipc/aux_wire.c src/ipc/wire.c -o build/unit/test_aux_wire
	build/unit/test_aux_wire
	python3 tests/unit/test_no_settings_prototype.py
	python3 tests/unit/test_repository_audit.py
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
propertyaux:
	sh tools/build_propertyaux.sh
check-propertyaux: propertyaux
	python3 tests/unit/test_propertyaux_plan.py
	python3 tests/unit/test_propertyaux_menu.py
	cd build/propertyaux && ./propertyaux-launcher ./test_style_queries
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_contract
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_contract badid
	sh tests/unit/test_readonly_fop.sh
