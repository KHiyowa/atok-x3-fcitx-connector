.PHONY: test probe check-probe audit worker check-ipc fcitx5 check-fcitx5 propertyaux check-propertyaux test-kana-save-policy test-kana-baseline test-dicset-profile test-dicset-inline test-span-link-anchor check-stage check-install nativeunit check-native-worker check-dicut-close-lifecycle test-gui-private-trial
test: test-kana-baseline test-dicset-profile test-dicset-inline test-span-link-anchor nativeunit test-gui-private-trial
	sh tests/unit/test_adapter.sh
	sh tests/unit/test_wire.sh
	mkdir -p build/unit
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g tests/unit/test_aux_wire.c src/ipc/aux_wire.c src/ipc/wire.c -o build/unit/test_aux_wire
	build/unit/test_aux_wire
	python3 tests/unit/test_no_settings_prototype.py
	python3 tests/unit/test_native_lifecycle_diagnostics.py
	python3 tests/unit/test_handoff_diagnostics.py
	python3 tests/unit/test_span_diagnostics.py
	python3 tests/unit/test_standard_docker_ctest_notice.py
	python3 -m unittest tests.unit.test_electronic_detail_report tests.unit.test_electronic_detail_report_commit
	python3 tests/unit/test_repository_audit.py
	python3 tests/unit/test_installer_main_port.py
	python3 -m unittest tests.unit.test_installed_gtk2_package tests.unit.test_installed_gtk2_launcher
test-gui-private-trial:
	python3 tests/unit/test_propertyaux_plan.py
	python3 tests/unit/test_gui_private_trial.py
	python3 tests/unit/test_gui_desktop_private_trial.py
	python3 tests/unit/test_gui_worker_main.py
check-stage:
	sh tools/docker/check-stage.sh
check-install:
	sh tools/docker/check-install.sh
nativeunit:
	python3 -m unittest tests.unit.test_native_worker_port tests.unit.test_native_worker_generation
check-native-worker: nativeunit
test-kana-save-policy:
	mkdir -p build/unit
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g tests/unit/test_kana_save_policy.c src/ipc/kana_save_policy.c -o build/unit/test_kana_save_policy
	build/unit/test_kana_save_policy
test-kana-baseline:
	mkdir -p build/unit
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc/ipc tests/unit/test_kana_baseline.c src/ipc/kana_baseline.c -o build/unit/test_kana_baseline
	build/unit/test_kana_baseline
test-dicset-profile:
	mkdir -p build/unit
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc/ipc tests/unit/test_dicset_profile.c src/ipc/dicset_profile.c -o build/unit/test_dicset_profile
	build/unit/test_dicset_profile
test-dicset-inline: worker
	CC='$(CC)' sh tests/unit/test_dicset_inline_utf8.sh
test-span-link-anchor:
	sh tests/unit/test_span_link_anchor.sh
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
check-ipc: worker
	python3 tests/ipc/check_worker.py
	python3 tests/ipc/check_native_save.py --worker-binary build/worker/atok-worker
	python3 tests/ipc/check_native_gui.py --worker-binary build/worker/atok-worker
	python3 tests/ipc/check_native_dicut.py --worker-binary build/worker/atok-worker
	python3 tests/ipc/check_dicut_negotiate.py --worker-binary build/worker/atok-worker
	python3 tests/ipc/check_dicut_permissions.py --worker-binary build/worker/atok-worker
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
	python3 tests/unit/test_dicut_plan.py
	python3 tests/unit/test_dicut_evidence.py
	python3 tests/unit/test_propertyaux_plan.py
	python3 tests/unit/test_propertyaux_menu.py
	cd build/propertyaux && ./propertyaux-launcher ./test_style_queries
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_contract
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_contract badid
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_contract dicut-start
	cd build/propertyaux && ./propertyaux-launcher ./test_shim_kana
	cd build/propertyaux && ATOK_TEST_MODE_ONLY=1 ./propertyaux-launcher ./test_shim_kana
	cd build/propertyaux && ATOK_TEST_MODE_ONLY=1 ATOK_TEST_GET_SAVE=1 ./propertyaux-launcher ./test_shim_kana
	cd build/propertyaux && ATOK_TEST_MODE_ONLY=1 ATOK_TEST_ROUTED_GUI=1 ATOK_TEST_GET_SAVE=1 ./propertyaux-launcher ./test_shim_kana
	sh tests/unit/test_readonly_fop.sh
check-dicut-close-lifecycle: propertyaux
	python3 tools/probe/check_dicut_close_lifecycle.py --bridge build/propertyaux
