CONFIG ?= GD
SCEN ?= act1_overtake
PYTHON ?= .venv/bin/python
HOSTBUILD := build-host
COMMON := target/common/libgdn_geom.c target/common/libgdn_dyn.c target/common/libgdn_ctl.c
HOST_CFLAGS := -O2 -Wall -Wextra -std=c11 -Itarget/common -D_DEFAULT_SOURCE

.PHONY: all host-tests target run dashboard clean
all: host-tests

host-tests:
	mkdir -p $(HOSTBUILD)
	clang $(HOST_CFLAGS) tests/host/test_geom.c target/common/libgdn_geom.c -lm -o $(HOSTBUILD)/test_geom
	clang $(HOST_CFLAGS) tests/host/test_dyn.c $(COMMON) -lm -o $(HOSTBUILD)/test_dyn
	clang $(HOST_CFLAGS) tests/host/test_rollout.c $(COMMON) target/common/gdn_rollout.c -lm -o $(HOSTBUILD)/test_rollout
	$(HOSTBUILD)/test_geom
	$(HOSTBUILD)/test_dyn
	$(HOSTBUILD)/test_rollout
	$(PYTHON) -m unittest discover -s tests/python -v

target:
	bash scripts/dev/build_all.sh $(CONFIG)

run:
	bash scripts/run_exp.sh $(CONFIG) $(SCEN)

dashboard:
	npm run dev --prefix host/dashboard

clean:
	rm -rf build build-host
