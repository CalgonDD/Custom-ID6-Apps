CC ?= cc
# Host executables carry .exe on Windows (MSYS2); the MShift control test names its program by path.
EXE := $(if $(filter Windows_NT,$(OS)),.exe,)
PYTHON ?= python3
TRANSPORT_PYTHON ?= $(PYTHON)
# Host GCC 14: legacy UI uses bounded/truncated strings and disjoint member arrays.
# These diagnostics do not alter the QNX compiler flags or runtime assertions.
CXXFLAGS ?= -O2 -std=gnu++98 -Wall -Wextra -Werror -Wno-subobject-linkage -Wno-format-truncation -Wno-restrict -fno-rtti -fno-exceptions
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -Werror
CORE = src/gauge_core.c
# Every shared header is a prerequisite, so no test binary is left built from old headers (full review S15).
HEADERS = $(wildcard src/*.h src/most/*.h src/*.def) src/mstrobe_patterns.h src/gauge_core.h src/drive_frame.h src/diagnostic_lease.h src/diag_link.h src/gateway_selection.h src/hmi_trace_sink.h src/hmi_trace_protocol.h src/gearbox_temp.h src/engine_family.h src/cbs.h src/mstrobe_roles.h
# diag_link.c + most/*.c carry the HSFZ-then-MOST link (see build.sh's own
# worker() helper): every worker links it, including mcodes, which never
# calls into it - collector.c's shared stop() clears diag_link.c's
# diag_running too, so the symbol must resolve in every binary.
TRANSPORT = src/diag_link.c src/most/dsi_bind.c src/most/dsi_client.c src/most/most_link.c src/most/most_proto.c
.PHONY: assets test test-hmi

assets:
	$(PYTHON) tools/make_mboost_art.py
	$(PYTHON) tools/make_drive_apps.py

build:
	mkdir -p build/state

build/mboost-collector: src/collector.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc $(filter %.c,$^) -lm -o $@

build/mshift-worker: src/collector.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DMSHIFT_ONLY $(filter %.c,$^) -lm -o $@

build/mhdlive-worker: src/collector.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DMHDLIVE_ONLY -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/mstrobe: src/mstrobe_worker.c src/most_vehicle.c src/most_vehicle.h $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# The MStrobe worker against the fake DSI + DME (tests/fake_most_mstrobe.c), every wait / 20 like mstrobe-fast.
FAKE_MOST_STROBE = tests/fake_most_mstrobe.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mstrobe-most-watchdog: src/mstrobe_worker.c src/most_vehicle.c src/most_vehicle.h $(CORE) $(TRANSPORT) $(FAKE_MOST_STROBE) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -DMSTROBE_TIME_DIV=20 -DDIAG_LOOP_WATCHDOG_S=2 -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@
build/mstrobe-most: src/mstrobe_worker.c src/most_vehicle.c src/most_vehicle.h $(CORE) $(TRANSPORT) $(FAKE_MOST_STROBE) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -DMSTROBE_TIME_DIV=20 -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# The steering-wheel flap button's learn and hold rules.
build/test-wheel-hold: tests/test_wheel_hold.c src/wheel_hold.c src/wheel_hold.h | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -o $@

# The Vehicle-data probe and the DSI client's guard against the fake DSI (tests/test_most_vehicle.c).
build/test-most-vehicle: tests/test_most_vehicle.c src/most_vehicle.c src/most_vehicle.h src/most/dsi_client.c src/most/dsi_client.h src/most/dsi_bind.c tests/fake_dsi.c tests/fake_dsi.h $(CORE) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests $(filter %.c,$^) -lm -o $@

# Save Diagnostics' plugin (src/savediag.cpp) on the host with a stand-in snapshot script (tests/test_savediag_page.cpp).
build/test-savediag-page: tests/test_savediag_page.cpp tests/stubs/bmw_list.h src/savediag.cpp src/dash_models_SaveDiag.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_savediag_page.cpp -x none build/hmi-test-core.o -lm -o $@

# The same worker with the Park/speed gates and Track mode (MSTROBE_GATES=1), so they stay tested.
# Patterns 10-39 at 1/20 of their time (tests/test_mstrobe.py NewPatternTest); and their own unit test.
build/mstrobe-fast: src/mstrobe_worker.c src/most_vehicle.c src/most_vehicle.h $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DMSTROBE_TIME_DIV=20 -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@
build/test-mstrobe-patterns: tests/test_mstrobe_patterns.c src/dash_models_MStrobe.h $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc tests/test_mstrobe_patterns.c -o $@

build/mstrobe-gated: src/mstrobe_worker.c src/most_vehicle.c src/most_vehicle.h $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DMSTROBE_GATES=1 -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/mcodes: src/collector.c src/most_vehicle.c src/wheel_hold.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DDIAG_ONLY -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# MCodes with the fake DSI library and fake DME (tests/fake_d*.c) in place of the head unit's
# MOST tunnel; tests/fake_most_mcodes.c chooses what the fake DME answers (ID6_FAKE_MOST=up).
FAKE_MOST = tests/fake_most_mcodes.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
# MBoost over the fake MOST tunnel: the gearbox read must pause, not stall the DME reads (tests/test_mboost_most.py).
FAKE_MOST_BOOST = tests/fake_most_mboost.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mshift-most: src/collector.c $(CORE) $(TRANSPORT) $(FAKE_MOST_BOOST) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -DMSHIFT_ONLY -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/mboost-most: src/collector.c $(CORE) $(TRANSPORT) $(FAKE_MOST_BOOST) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# The F303 slot: the lease is held for the whole read (tests/test_engine_slot.c).
build/test-engine-slot: tests/test_engine_slot.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# MTemps' worker on the fake MOST tunnel (tests/test_warm_worker.py, diesel over MOST).
build/mtemp-most: src/warm_worker.c src/warm_frame.h $(CORE) $(TRANSPORT) $(FAKE_MOST_BOOST) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/mcodes-most: src/collector.c src/most_vehicle.c src/wheel_hold.c $(CORE) $(TRANSPORT) $(FAKE_MOST) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DDIAG_ONLY -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@


# MService (2026-12-08): the worker with relative paths (state/...), run in a temporary folder by
# tests/test_mservice_worker.py against a fake head unit; and its --km against the fake DSI.
MSERVICE_W = src/mservice_worker.c src/sh_request.c src/sh_request.h src/diagnostic_lease.h
build/mservice-host: $(MSERVICE_W) $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DMS_HISTORY_FILE='"state/servicehistory.bin"' -DMS_DATA_DIR='"state/MServiceData"' 		-DMS_LOG_FILE='"state/MService-log.txt"' -DMS_FILE_WAIT_MS=1500 -DCBS_POLL_MS=50 $(filter %.c,$^) -lm -o $@
FAKE_MOST_SERVICE = tests/fake_most_mservice.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mservice-most: $(MSERVICE_W) $(CORE) $(TRANSPORT) $(FAKE_MOST_SERVICE) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DMS_HISTORY_FILE='"state/servicehistory.bin"' -DMS_DATA_DIR='"state/MServiceData"' -DMS_LOG_FILE='"state/MService-log.txt"' -DMS_FILE_WAIT_MS=1500 -DCBS_POLL_MS=50 -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-cbs: tests/test_cbs.c src/cbs.h | build
	$(CC) $(CFLAGS) -Isrc tests/test_cbs.c -o $@

build/test-mservice-km: tests/test_mservice_km.c $(MSERVICE_W) $(CORE) $(TRANSPORT) tests/fake_dsi.c tests/fake_dsi.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -pthread -DMOST_HOST -Isrc -Itests -DMS_LOG_FILE='"build/test-mservice-km.log"' 		tests/test_mservice_km.c src/sh_request.c $(CORE) $(TRANSPORT) tests/fake_dsi.c -lm -o $@

build/sh-request-host.o: src/sh_request.c src/sh_request.h | build
	$(CC) $(CFLAGS) -Isrc -c src/sh_request.c -o $@

build/test-mstrobe-page: tests/test_mstrobe_page.cpp tests/stubs/bmw_list.h src/mstrobe.cpp src/dash_models_MStrobe.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o build/sh-request-host.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mstrobe_page.cpp -x none build/hmi-test-core.o build/sh-request-host.o -lm -o $@

build/test-mservice-page: tests/test_mservice_page.cpp tests/stubs/bmw_list.h src/mservice.cpp src/cbs.h src/dash_models_MService.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o build/sh-request-host.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mservice_page.cpp -x none build/hmi-test-core.o build/sh-request-host.o -lm -o $@


HMI_INPUTS = tests/test_plugin_state.cpp tests/stubs/bmw_list.h src/plugin_factory.h src/hmi_deadline.h src/dial_scales.h src/shift_assets.h src/shift_range.h src/debug_trace.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h src/mboost.cpp src/mshift.cpp src/mhdlive.cpp src/mcodes.cpp src/mstrobe.cpp
# -DHMI_RESCUE: like the car build, every app carries the freeze rescue (host: never finds tHMI_App).
HMI_FLAGS = -x c++ -pthread -DHMI_RESCUE -Itests/stubs -Isrc -Iprivate -Idata -Dclock_gettime=hmi_test_clock_gettime -Dopen=hmi_test_open
HMI_BINS = build/test-plugin-MBoost build/test-plugin-MShift build/test-plugin-MHDLive build/test-plugin-MCodes build/test-plugin-MStrobe

build/hmi-test-core.o: $(CORE) src/gauge_core.h | build
	$(CC) $(CFLAGS) -Isrc -Dclock_gettime=hmi_test_clock_gettime -c $< -o $@

build/test-plugin-MBoost: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=1 -DTEST_PAGE=104 -DTEST_BUTTON=41 -DTEST_BUDGET=3 -DTEST_OVERLAP tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-plugin-MShift: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=2 -DTEST_PAGE=101 -DTEST_BUTTON=81 -DTEST_BUDGET=3 -DTEST_OVERLAP tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

# The old 250 ms tick (HMI_FAST_DRAW=0; the default is now the 100 ms tick): the same state tests must hold.
build/test-plugin-MBoost-slow: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DHMI_FAST_DRAW=0 -DTEST_APP=1 -DTEST_PAGE=104 -DTEST_BUTTON=41 -DTEST_BUDGET=3 -DTEST_OVERLAP tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-plugin-MShift-slow: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DHMI_FAST_DRAW=0 -DTEST_APP=2 -DTEST_PAGE=101 -DTEST_BUTTON=81 -DTEST_BUDGET=3 -DTEST_OVERLAP tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-plugin-MHDLive: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=3 -DTEST_PAGE=105 -DTEST_BUTTON=23 -DTEST_BUDGET=2 tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-plugin-MCodes: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=4 -DTEST_PAGE=101 -DTEST_BUTTON=21 -DTEST_BUDGET=2 tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-plugin-MStrobe: $(HMI_INPUTS) build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=6 -DTEST_PAGE=100 -DTEST_BUTTON=20 -DTEST_BUDGET=2 tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

# The redesigned MBoost plugin with live frames (tests/test_mboost.cpp).
build/test-mboost: tests/test_mboost.cpp tests/stubs/bmw_list.h src/mboost.cpp src/boost_prefs.h src/small_file.h src/boost_signals.def src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mboost.cpp -x none build/hmi-test-core.o -lm -o $@

# MTemps and MLaunch plugins (tests/test_warm_launch.cpp): freeze rules, and MLaunch's shown time.
build/test-mtemp: tests/test_warm_launch.cpp tests/stubs/bmw_list.h src/mtemps.cpp src/warm_frame.h src/warm_progress.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_WARM tests/test_warm_launch.cpp -x none build/hmi-test-core.o -lm -o $@

build/launch-timer.o: src/launch_timer.c src/launch_timer.h | build
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

build/test-mlaunch: tests/test_warm_launch.cpp tests/stubs/bmw_list.h src/mlaunch.cpp src/launch_records.h src/dash_models_MLaunch.h src/dash_ctl.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/launch-timer.o build/hmi-test-core.o build/dash-screen | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_LAUNCH tests/test_warm_launch.cpp -x none build/launch-timer.o build/hmi-test-core.o -lm -o $@

# M Apps (src/mapps.cpp): the five apps in one plugin at their moved ids, one CDS registration per property.
build/test-mapps: tests/test_mapps.cpp tests/stubs/bmw_list.h src/mapps.cpp src/mapps_ids.h src/mshift.cpp src/mboost.cpp src/mtemps.cpp src/mlaunch.cpp src/mstrobe.cpp src/dash_ctl.h src/screen_control.h plugin/MApps.xml build/launch-timer.o build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mapps.cpp -x none build/launch-timer.o build/hmi-test-core.o -lm -o $@

# The MTemps worker on the host (its HSFZ requests are checked by tests/test_warm_worker.py).
build/mtemp: src/warm_worker.c src/warm_frame.h $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DID6_DATA_ROOT='"build/state"' src/warm_worker.c $(CORE) $(TRANSPORT) -lm -o $@


# MCodes' page test checks BMW's titles, so it lives with them in native/private/ (not published).
build/test-mcodes-page: private/test_mcodes_page.cpp $(HMI_INPUTS) data/dme_descriptions.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) private/test_mcodes_page.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-backoff-MBoost: tests/test_worker_backoff.cpp $(HMI_INPUTS) src/worker_backoff.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=1 tests/test_worker_backoff.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-backoff-MShift: tests/test_worker_backoff.cpp $(HMI_INPUTS) src/worker_backoff.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_APP=2 tests/test_worker_backoff.cpp -x none build/hmi-test-core.o -lm -o $@

# MShift freeze test builds (src/mshift.cpp): lean draw (default), old draw, no writes, slow writes.
MSHIFT_MODE_BINS = build/test-mshift-lean build/test-mshift-old build/test-mshift-mode1 build/test-mshift-mode2
MSHIFT_MODE_INPUTS = tests/test_mshift_modes.cpp tests/stubs/bmw_list.h src/mshift.cpp src/shift_assets.h src/shift_range.h src/drive_frame.h build/hmi-test-core.o
build/test-mshift-lean: $(MSHIFT_MODE_INPUTS) | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DMSHIFT_PLAIN_PAGE=0 -DMSHIFT_WRITE_MODE=0 -DMSHIFT_LEAN_DRAW=1 tests/test_mshift_modes.cpp -x none build/hmi-test-core.o -lm -o $@
build/test-mshift-old: $(MSHIFT_MODE_INPUTS) | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DMSHIFT_PLAIN_PAGE=0 -DMSHIFT_WRITE_MODE=0 -DMSHIFT_LEAN_DRAW=0 tests/test_mshift_modes.cpp -x none build/hmi-test-core.o -lm -o $@
build/test-mshift-mode1: $(MSHIFT_MODE_INPUTS) | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DMSHIFT_PLAIN_PAGE=0 -DMSHIFT_WRITE_MODE=1 tests/test_mshift_modes.cpp -x none build/hmi-test-core.o -lm -o $@
build/test-mshift-mode2: $(MSHIFT_MODE_INPUTS) | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DMSHIFT_PLAIN_PAGE=0 -DMSHIFT_WRITE_MODE=2 tests/test_mshift_modes.cpp -x none build/hmi-test-core.o -lm -o $@
# The rescue watcher with real pthreads and a fake tHMI_App (no OS scheduling is changed).
build/test-hmi-rescue: tests/test_hmi_rescue.cpp src/hmi_rescue.h src/cds_subscribe.h src/car_use.h | build
	$(CXX) $(CXXFLAGS) -pthread -Isrc tests/test_hmi_rescue.cpp -o $@
# The MShift plugin class itself with the rescue compiled in (freeze rules + lifecycle with the thread).
build/test-plugin-MShift-rescue: $(HMI_INPUTS) src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -pthread -DHMI_RESCUE -DTEST_APP=2 -DTEST_PAGE=101 -DTEST_BUTTON=81 -DTEST_BUDGET=3 -DTEST_OVERLAP tests/test_plugin_state.cpp -x none build/hmi-test-core.o -lm -o $@

test-hmi: $(HMI_BINS) build/test-mboost build/test-mtemp build/test-mlaunch build/test-mapps build/test-plugin-MBoost-slow build/test-plugin-MShift-slow build/test-backoff-MBoost build/test-backoff-MShift $(MSHIFT_MODE_BINS) build/test-hmi-rescue build/test-plugin-MShift-rescue
	./build/test-plugin-MBoost
	./build/test-mboost
	./build/test-plugin-MShift
	./build/test-plugin-MBoost-slow
	./build/test-plugin-MShift-slow
	./build/test-plugin-MHDLive
	./build/test-plugin-MCodes
	./build/test-plugin-MStrobe
	./build/test-mtemp
	./build/test-mapps
	./build/test-mlaunch
	@# The page layout checks need BMW's titles (native/private/, not published): skipped in a public build.
	@if test -f private/test_mcodes_page.cpp; then $(MAKE) --no-print-directory build/test-mcodes-page && ./build/test-mcodes-page; else echo "test-mcodes-page skipped: needs native/private/ (BMW fault titles)"; fi
	./build/test-backoff-MBoost
	./build/test-backoff-MShift
	./build/test-mshift-lean
	./build/test-mshift-old
	./build/test-mshift-mode1
	./build/test-mshift-mode2
	./build/test-hmi-rescue
	./build/test-plugin-MShift-rescue

build/test-trace-sink: tests/test_trace_sink.c src/hmi_trace_sink.h src/hmi_trace_protocol.h | build
	$(CC) $(CFLAGS) -Isrc $< -o $@

build/test-gateway-selection: tests/test_gateway_selection.c src/gateway_selection.h | build
	$(CC) $(CFLAGS) -Isrc $< -o $@

# The memory button helper in every picture program (issue 49), with a stand-in MOST (tests/fake_most_buttons.c).
BUTTONS = src/memory_buttons.c src/most/dsi_client.c src/most/dsi_bind.c tests/fake_dsi.c tests/fake_most_buttons.c
BUTTONS_IN = $(BUTTONS) src/memory_buttons.h src/most/dsi_client.h src/most/dsi_abi.h tests/fake_dsi.h
SCREEN_CC = $(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests
# The packs' pictures are zlib-compressed (src/screen_pack.h, 2026-12-19). MSYS2 without zlib-devel: its runtime
# zlib with the ucrt64 header.
ZLIB ?= $(if $(and $(wildcard /usr/bin/msys-z.dll),$(if $(wildcard /usr/include/zlib.h),,1)),-idirafter /ucrt64/include /usr/bin/msys-z.dll,-lz)

# MShift full-screen (2026-11-26): the program (host build with src/screen_fake.h) and the plugin's control of it.
build/mshift-screen: src/mshift_screen.c src/screen_pack.h src/screen_layer.h src/screen_fake.h src/shift_view.h src/screen_control.h src/shift_assets.h src/shift_range.h $(BUTTONS_IN) | build
	$(SCREEN_CC) $< $(BUTTONS) $(ZLIB) -o $@

build/test-cds-oil: tests/test_cds_oil.c src/cds_oil.h | build
	$(CC) -O2 -std=c99 -Wall -Wextra -Werror -Isrc tests/test_cds_oil.c -o $@

build/test-shift-range: tests/test_shift_range.c src/shift_view.h src/shift_range.h src/shift_assets.h src/screen_control.h | build
	$(CC) -O2 -std=c99 -Wall -Wextra -Werror -Isrc tests/test_shift_range.c -o $@

build/test-mshift-screen-control: tests/test_mshift_screen_control.cpp tests/stubs/bmw_list.h src/mshift.cpp src/screen_control.h src/shift_assets.h src/shift_range.h build/hmi-test-core.o build/mshift-screen | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) '-DMSHIFT_SCREEN_PROGRAM="build/mshift-screen$(EXE)"' '-DMSHIFT_SCREEN_PACK="plugin/MShift_screen.pak"' tests/test_mshift_screen_control.cpp -x none build/hmi-test-core.o -lm -o $@

# MHDLive full-screen (2026-11-27): the program (host build with src/screen_fake.h) and the plugin's control of it.
# Page 100 is the plain page now, so the plugin state test uses the Maps page (105) and Map 3 (23).
build/mhd-screen: src/mhd_screen.c src/mhd_view.h src/map_names.h src/screen_pack.h src/screen_layer.h src/screen_fake.h src/screen_control.h $(BUTTONS_IN) | build
	$(SCREEN_CC) $< $(BUTTONS) $(ZLIB) -o $@

# The V2 look (2026-12-11): the same plugin with the V2 pack installed and a stand-in worker.
build/test-mhd-v2-control: tests/test_mhd_v2_control.cpp tests/stubs/bmw_list.h src/mhdlive.cpp src/screen_control.h build/hmi-test-core.o build/mhd-screen | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) '-DMHD_SCREEN_PROGRAM="build/mhd-screen$(EXE)"' '-DMHD_SCREEN_PACK="plugin/mhdlive-v2/MHDLive_screen.pak"' tests/test_mhd_v2_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-mhd-screen-control: tests/test_mhd_screen_control.cpp tests/stubs/bmw_list.h src/mhdlive.cpp src/screen_control.h build/hmi-test-core.o build/mhd-screen | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) '-DMHD_SCREEN_PROGRAM="build/mhd-screen$(EXE)"' '-DMHD_SCREEN_PACK="plugin/MHDLive_screen.pak"' tests/test_mhd_screen_control.cpp -x none build/hmi-test-core.o -lm -o $@


# Airplay app: the plugin's control of the receiver, and the CarPlay hand-over's guards and service read.
build/test-airplay-control: tests/test_airplay_control.cpp tests/stubs/bmw_list.h src/airplay_app.cpp src/carplay_handover.h src/small_file.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) '-DAIRPLAY_RECEIVER="build/airplay-receiver-stand-in"' '-DAIRPLAY_DIR="build"' tests/test_airplay_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-carplay-handover: tests/test_carplay_handover.cpp src/carplay_handover.h | build
	$(CXX) $(CXXFLAGS) -Isrc tests/test_carplay_handover.cpp -o $@

# Full-screen MTemps / MBoost / MLaunch (2026-11-27): the program (host build) and each plugin's control of it.
# M Apps v2 (2026-12-07): the one full-screen window for its five apps (host build with src/screen_fake.h).
build/mapps-screen: src/mapps_screen.c src/dash_view.h src/shift_view.h src/screen_pack.h src/screen_layer.h src/screen_fake.h src/screen_control.h src/shift_assets.h src/shift_range.h $(BUTTONS_IN) | build
	$(SCREEN_CC) $< $(BUTTONS) $(ZLIB) -o $@

build/test-screen-pack-index: tests/test_screen_pack_index.c src/screen_pack.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -Isrc $< $(ZLIB) -o $@
build/test-screen-layer: tests/test_screen_layer.c src/screen_layer.h src/screen_fake.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -Isrc $< -ldl -o $@
# App languages (2026-12-21): tr() in src/lang.h.
build/test-mhd-letters: tests/test_mhd_letters.c src/mhd_view.h src/dash_view.h src/screen_pack.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -Isrc $< $(ZLIB) -o $@
# Map names (2026-12-27): the reader BM3, MG Flasher and MHD's V2 screen share. Also as C89 and C++98, like the car's compiler.
build/test-map-names: tests/test_map_names.c src/map_names.h | build
	$(CC) -std=c89 -pedantic -Wall -Wextra -Werror -Isrc -fsyntax-only -x c src/map_names.h
	$(CXX) -std=c++98 -pedantic -Wall -Wextra -Werror -Wno-unused-function -fno-exceptions -fno-rtti -Isrc -fsyntax-only -x c++ src/map_names.h
	$(CC) $(CFLAGS) -Isrc $< -o $@
build/test-lang: tests/test_lang.c src/lang.h | build
	$(CC) $(CFLAGS) -Isrc $< -lpthread -o $@

build/test-dash-view-fit: tests/test_dash_view_fit.c src/dash_view.h src/screen_pack.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -Isrc $< $(ZLIB) -o $@
build/test-dash-graph: tests/test_dash_graph.c src/dash_view.h src/screen_pack.h | build
	$(CC) $(CFLAGS) -Wno-unused-function -Isrc $< $(ZLIB) -o $@
build/dash-screen: src/dash_screen.c src/dash_view.h src/screen_pack.h src/screen_layer.h src/screen_fake.h src/screen_control.h $(BUTTONS_IN) | build
	$(SCREEN_CC) $< $(BUTTONS) $(ZLIB) -o $@

DASH_INPUTS = tests/test_dash_control.cpp tests/stubs/bmw_list.h src/dash_ctl.h src/screen_control.h build/hmi-test-core.o build/dash-screen
build/test-dash-MTemps: $(DASH_INPUTS) src/mtemps.cpp src/dash_models_MTemps.h | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DDASH_APP=1 tests/test_dash_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-dash-MBoost: $(DASH_INPUTS) src/mboost.cpp src/dash_models_MBoost.h | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DDASH_APP=2 tests/test_dash_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-dash-MLaunch: $(DASH_INPUTS) src/mlaunch.cpp src/dash_models_MLaunch.h build/launch-timer.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DDASH_APP=3 tests/test_dash_control.cpp -x none build/launch-timer.o build/hmi-test-core.o -lm -o $@

build/test-dash-MStrobe: $(DASH_INPUTS) src/mstrobe.cpp src/dash_models_MStrobe.h | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DDASH_APP=5 tests/test_dash_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-dash-MCodes: $(DASH_INPUTS) src/mcodes.cpp src/dash_models_MCodes.h data/dme_descriptions.h | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DDASH_APP=6 tests/test_dash_control.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-hmi-deadline: tests/test_hmi_deadline.c src/hmi_deadline.h | build
	$(CC) $(CFLAGS) -Isrc $< -o $@

# bootmod3 (BM3): the pure protocol module (marker matcher, request bytes).
BM3_PROTO = src/bm3_proto.c src/bm3_proto.h src/bm3_profiles.h
build/test-bm3-proto: tests/test_bm3_proto.c $(BM3_PROTO) | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -o $@

# The BM3 worker on the host (tests/test_bm3_worker.py against a fake bootmod3 DME).
build/bm3-host: src/bm3_worker.c $(BM3_PROTO) $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-bm3-page: tests/test_bm3_page.cpp tests/stubs/bmw_list.h src/bm3.cpp src/map_names.h src/dash_models_BM3.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_bm3_page.cpp -x none build/hmi-test-core.o -lm -o $@

# MHybrid (2026-12-10): the pure protocol module.
HYBRID_PROTO = src/hybrid_proto.c src/hybrid_proto.h
build/test-hybrid-proto: tests/test_hybrid_proto.c $(HYBRID_PROTO) | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -lm -o $@

# The MHybrid worker on the host (tests/test_mhybrid_worker.py against a fake gateway), and on a simulated MOST
# tunnel (tests/fake_most_mhybrid.c).
build/mhybrid-host: src/mhybrid_worker.c src/hybrid_frame.h $(HYBRID_PROTO) $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@
FAKE_MOST_MHYBRID = tests/fake_most_mhybrid.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mhybrid-most: src/mhybrid_worker.c src/hybrid_frame.h $(HYBRID_PROTO) $(CORE) $(TRANSPORT) $(FAKE_MOST_MHYBRID) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-mhybrid-page: tests/test_mhybrid_page.cpp tests/stubs/bmw_list.h src/mhybrid.cpp src/hybrid_frame.h src/dash_models_MHybrid.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mhybrid_page.cpp -x none build/hmi-test-core.o -lm -o $@

# MGFlasher (MG Flasher Custom Code 7.3): the pure protocol module.
MGF_PROTO = src/mgf_proto.c src/mgf_proto.h
build/test-mgf-proto: tests/test_mgf_proto.c $(MGF_PROTO) | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -o $@

# The MGFlasher worker on the host (tests/test_mgf_worker.py against a fake MG Flasher DME).
build/mgf-host: src/mgf_worker.c $(MGF_PROTO) $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# The same worker on a simulated MOST tunnel (tests/fake_most_mgf.c): MGFlasher over MOST like BM3.
FAKE_MOST_MGF = tests/fake_most_mgf.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mgf-most: src/mgf_worker.c $(MGF_PROTO) $(CORE) $(TRANSPORT) $(FAKE_MOST_MGF) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-mgf-page: tests/test_mgf_page.cpp tests/stubs/bmw_list.h src/mgflasher.cpp src/map_names.h src/dash_models_MGFlasher.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mgf_page.cpp -x none build/hmi-test-core.o -lm -o $@

build/test-core: tests/test_core.c $(CORE) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -lm -o $@

# The new apps of the release after v2.1.0, from the tyres-temps branch (2026-12-21).
# MTyres: its loop against the fake DSI, and that the worker compiles.
build/mtyres-host: src/mtyres_worker.c src/most_vehicle.c src/most_vehicle.h src/tyre_frame.h src/most/dsi_client.c src/most/dsi_bind.c tests/fake_dsi.c $(CORE) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests $(filter %.c,$^) tests/most_fake_bind_stub.c -lm -o $@

build/test-mtyres-worker: tests/test_mtyres_worker.c src/most_vehicle.c src/most_vehicle.h src/tyre_frame.h src/most/dsi_client.c src/most/dsi_client.h src/most/dsi_bind.c tests/fake_dsi.c tests/fake_dsi.h $(CORE) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests $(filter %.c,$^) -lm -o $@

# MDrive (2026-12-15) and its Engine Health helper (2026-12-19).
build/mdrive-core.o: src/mdrive_core.c src/mdrive_core.h | build
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

build/test-mdrive-core: tests/test_mdrive_core.c src/mdrive_core.c src/mdrive_core.h | build
	$(CC) $(CFLAGS) -Isrc $(filter %.c,$^) -lm -o $@

build/test-mdrive-page: tests/test_mdrive_page.cpp tests/stubs/bmw_list.h src/mdrive.cpp src/sport_gauge.h src/tyre_frame.h src/mdrive_core.c src/mdrive_core.h src/dash_models_MDrive.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o build/mdrive-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mdrive_page.cpp -x none build/hmi-test-core.o build/mdrive-core.o -lm -o $@
# MTyres (2026-12-25): MDrive's Tyres view and its Options as an app of their own, the same source (src/mtyres.cpp).
build/test-sport-gauge: tests/test_sport_gauge.cpp src/sport_gauge.h | build
	$(CXX) $(CXXFLAGS) $< -o $@

build/test-mtyres-page: tests/test_mdrive_page.cpp tests/stubs/bmw_list.h src/mdrive.cpp src/mtyres.cpp src/tyre_frame.h src/mdrive_core.c src/mdrive_core.h src/dash_models_MTyres.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o build/mdrive-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) -DTEST_MTYRES tests/test_mdrive_page.cpp -x none build/hmi-test-core.o build/mdrive-core.o -lm -o $@

build/mdrive-health-host: src/mdrive_health_worker.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

# MxDrive: its worker against a fake xDrive car, over HSFZ and MOST.
build/mxdrive-host: src/mxdrive_worker.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

FAKE_MOST_MXD = tests/fake_most_mxdrive.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mxdrive-most: src/mxdrive_worker.c $(CORE) $(TRANSPORT) $(FAKE_MOST_MXD) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-mxdrive-page: tests/test_mxdrive_page.cpp tests/stubs/bmw_list.h src/mxdrive.cpp src/dash_models_MxDrive.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mxdrive_page.cpp -x none build/hmi-test-core.o -lm -o $@

# MDPF: its worker against fake DDE7 and DDE8 diesels, over HSFZ and MOST.
build/mdpf-host: src/mdpf_worker.c $(CORE) $(TRANSPORT) $(HEADERS) | build
	$(CC) $(CFLAGS) -Isrc -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

FAKE_MOST_MDPF = tests/fake_most_mdpf.c tests/fake_dsi.c tests/fake_dme.c tests/fake_dsi.h tests/fake_dme.h
build/mdpf-most: src/mdpf_worker.c $(CORE) $(TRANSPORT) $(FAKE_MOST_MDPF) $(HEADERS) | build
	$(CC) $(CFLAGS) -pthread -DMOST_HOST -Isrc -Itests -DID6_DATA_ROOT='"build/state"' $(filter %.c,$^) -lm -o $@

build/test-mdpf-page: tests/test_mdpf_page.cpp tests/stubs/bmw_list.h src/mdpf.cpp src/dash_models_MDPF.h src/dash_ctl.h src/screen_control.h src/hmi_rescue.h src/cds_subscribe.h src/car_use.h build/hmi-test-core.o | build
	$(CXX) $(CXXFLAGS) $(HMI_FLAGS) tests/test_mdpf_page.cpp -x none build/hmi-test-core.o -lm -o $@

NEWAPPS = build/mtyres-host build/test-mtyres-worker build/test-mdrive-core build/test-sport-gauge build/test-mdrive-page build/test-mtyres-page build/mdrive-health-host build/mxdrive-host build/mxdrive-most build/test-mxdrive-page build/mdpf-host build/mdpf-most build/test-mdpf-page

test: test-hmi $(NEWAPPS) build/test-cbs build/mstrobe-fast build/test-mstrobe-patterns build/test-mstrobe-page build/mservice-most build/mboost-collector build/mshift-worker build/mhdlive-worker build/mcodes build/mcodes-most build/mstrobe build/mstrobe-gated build/mstrobe-most build/mboost-most build/mshift-most build/mtemp build/mtemp-most build/test-core build/test-hmi-deadline build/test-gateway-selection build/test-trace-sink build/test-most-vehicle build/test-mshift-screen-control build/test-shift-range build/test-cds-oil build/test-mhd-screen-control build/test-mhd-v2-control build/test-dash-MTemps build/test-dash-MBoost build/test-dash-MLaunch build/test-dash-MStrobe build/test-dash-MCodes build/test-airplay-control build/test-carplay-handover build/mapps-screen build/dash-screen build/test-screen-layer build/test-dash-view-fit build/test-dash-graph build/test-lang build/test-map-names build/test-mhd-letters build/test-screen-pack-index build/mshift-screen build/mservice-host build/test-mservice-km build/test-mservice-page build/test-bm3-proto build/bm3-host build/test-bm3-page build/test-mgf-proto build/mgf-host build/mgf-most build/test-mgf-page build/test-hybrid-proto build/mhybrid-host build/mhybrid-most build/test-mhybrid-page build/test-savediag-page build/test-engine-slot build/test-wheel-hold build/test-mtools build/test-mtools-plugin
	./build/test-core
	./build/test-engine-slot
	./build/test-bm3-proto
	$(PYTHON) -B tests/test_bm3_worker.py
	./build/test-bm3-page
	./build/test-mgf-proto
	./build/test-hybrid-proto
	./build/test-mhybrid-page
	./build/test-savediag-page
	$(PYTHON) -B tests/test_mgf_worker.py
	$(PYTHON) -B tests/test_mhybrid_worker.py
	./build/test-mgf-page
	./build/test-cbs
	./build/test-mstrobe-patterns
	./build/test-mstrobe-page
	./build/test-mservice-km
	./build/test-mservice-page
	$(PYTHON) -B tests/test_mservice_worker.py
	$(PYTHON) -B tests/test_mservice_cbs.py
	$(PYTHON) -B tests/test_mservice_most.py
	./build/test-mshift-screen-control
	./build/test-shift-range
	./build/test-cds-oil
	$(PYTHON) -B tests/test_upstream_ports.py
	$(PYTHON) -B tests/test_mshift_screen.py
	./build/test-mhd-screen-control
	./build/test-mhd-v2-control
	./build/test-dash-MTemps
	./build/test-dash-MBoost
	./build/test-dash-MStrobe
	./build/test-dash-MCodes
	./build/test-dash-MLaunch
	./build/test-airplay-control
	./build/test-carplay-handover
	./build/test-screen-layer
	./build/test-dash-view-fit
	./build/test-dash-graph
	ID6_LANG_FILE=/nonexistent ./build/test-lang build
	./build/test-mhd-letters
	./build/test-map-names
	$(PYTHON) -B tests/test_make_lang.py
	$(PYTHON) -B tests/test_make_lang_pack.py
	cp plugin/MTools_screen.pak build/index-check.pak && $(PYTHON) -B tools/pack_index.py build/index-check.pak
	$(PYTHON) -B tools/pack_index.py --old build/index-check.pak build/index-check-old.pak
	./build/test-screen-pack-index build/index-check.pak build build/index-check-old.pak
	@# AirPlay's pack stays uncompressed: its receiver (a separate GPL program) has no inflate (emulator v17: black screen)
	$(PYTHON) -B -c "import sys; sys.path.insert(0, 'tools'); import pack_index as P; d = open('plugin/Airplay_screen.pak', 'rb').read(); assert P.with_index(d, False) == d, 'Airplay_screen.pak is compressed'"
	$(PYTHON) -B tests/test_dash_screen.py
	$(PYTHON) -B tests/test_mapps_screen.py
	$(PYTHON) -B tests/test_mapps_options.py
	$(PYTHON) -B tests/test_mapps_strip_accent.py
	$(PYTHON) -B tests/test_mhd_screen.py
	$(PYTHON) -B tests/test_mhd_v2_screen.py
	./build/test-most-vehicle
	./build/test-wheel-hold
	./build/test-mtyres-worker
	./build/test-mdrive-core
	./build/test-sport-gauge
	./build/test-mdrive-page
	./build/test-mtyres-page
	$(PYTHON) -B tests/test_mdrive_health_worker.py
	$(PYTHON) -B tests/test_mxdrive_worker.py
	./build/test-mxdrive-page
	$(PYTHON) -B tests/test_mdpf_worker.py
	./build/test-mdpf-page
	./build/test-hmi-deadline
	./build/test-gateway-selection
	"$(TRANSPORT_PYTHON)" -B tests/test_transport.py
	$(PYTHON) -B tests/test_mhd_transport.py
	$(PYTHON) -B tests/test_drive_apps.py
	$(PYTHON) -B tests/test_mcodes.py
	$(PYTHON) -B tests/test_mcodes_most.py
	$(PYTHON) -B tests/test_mstrobe.py $(STROBE_TESTS)
	$(PYTHON) -B tests/test_mboost_most.py
	$(PYTHON) -B tests/test_warm_worker.py
	$(PYTHON) -B tests/test_reconnect.py
	$(PYTHON) -B tests/test_trace_sink.py
	$(PYTHON) -B tests/test_plugin_xml.py
	$(PYTHON) -B tests/test_airplay_settings.py
	$(PYTHON) -B tests/test_plain_names.py
	$(PYTHON) -B tests/test_page_stills.py
	$(PYTHON) -B tests/test_design_pack_graphs.py
	$(PYTHON) -B tests/test_mtools_accent_pages.py
	cd build/mt && ./picture_guard && ./hero_path && ./weather && ./mtools_reap
	LOOK_TEST_WORK=build/mt/look_work $(PYTHON) -I -B mtools/tests/test_look_tool.py build/mt/look_tool$(EXE)
	./build/test-mtools-plugin

# MTools' own PC tests that need no zlib or car files (full review S15): the picture probation (the safety net that
# brings the factory picture back), the M-car picture path, the weather effect and the effect-worker reaping.
# png_check and accent_core need zlib, the .py tool tests need private car files: run those by hand (mtools/README.md).
build/test-mtools-plugin: mtools/tests/test_mtools_accent_plugin.cpp mtools/src/mtools_plugin.cpp mtools/src/dash_models_MTools.h | build
	g++ -O2 -std=gnu++98 -Wall -Wextra -Werror -Wno-subobject-linkage -Wno-format-truncation -Wno-restrict -fno-rtti \
	  -fno-exceptions -Dclock_gettime=hmi_test_clock_gettime -Imtools/tests/host_include -Itests/stubs -Isrc -Imtools/src \
	  mtools/tests/test_mtools_accent_plugin.cpp -o $@

build/test-mtools: mtools/tests/test_picture_guard.c mtools/tests/test_hero_path.c mtools/tests/test_weather.c mtools/tests/test_mtools_reap.c $(wildcard mtools/src/*.h mtools/src/*.c mtools/include/*.h) | build
	mkdir -p build/mt
	for t in picture_guard hero_path weather mtools_reap; do $(CC) -O2 -std=gnu99 -Wall -Wextra -Werror -Imtools/src -Imtools/include mtools/tests/test_$$t.c -lm -o build/mt/$$t || exit 1; done
	$(CC) -O2 -std=gnu99 -Wall -Wextra -Werror -Wno-format-truncation -Wdeclaration-after-statement -DACCENT_HOST_TEST -DBUILD_ID='"host"' -Isrc -Imtools/src -Imtools/include mtools/src/look_tool.c src/build_id.c -o build/mt/look_tool$(EXE)
	touch $@
