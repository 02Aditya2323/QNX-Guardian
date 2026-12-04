# QNX Guardian — top-level Makefile.
#
#   make host-tests            # compile and run unit tests on the Mac (clang)
#   make target CONFIG=GD      # cross-compile every target binary into build/GD/
#   make target CONFIG=GDK     # GD without the app sender checks  (R2 reference)
#   make target CONFIG=KR1     # supervisor passthrough             (R1 knockout)
#   make target CONFIG=KR5A    # heartbeat checks compiled out      (R5a knockout)
#   make target CONFIG=KR5B    # disconnect-pulse handling compiled out (R5b)
#
# Cross-compile goes through OrbStack (qcc is a Linux x86_64 tool that
# produces QNX aarch64le ELFs). See scripts/dev/build_target.sh for the
# invocation pattern; this Makefile replicates it internally for the full tree.

ROOT       := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
CONFIG     ?= GD
BUILD      := $(ROOT)/build/$(CONFIG)
HOSTBUILD  := $(ROOT)/build-host

CC_HOST    := clang
HOST_CFLAGS := -O2 -Wall -Wextra -std=c11 -I$(ROOT)/target/common -D_DEFAULT_SOURCE

# Config-specific compile flags
CONFIG_CFLAGS_GD    :=
CONFIG_CFLAGS_GDK   := -DGDN_NO_APP_SENDER_CHECK
CONFIG_CFLAGS_KR1   := -DGDN_SUP_PASSTHROUGH
CONFIG_CFLAGS_KR5A  := -DGDN_NO_HB
CONFIG_CFLAGS_KR5B  := -DGDN_IGNORE_DISCONNECT
CONFIG_CFLAGS := $(CONFIG_CFLAGS_$(CONFIG))

TGT_CFLAGS := -O2 -Wall -Wextra -std=c11 -I$(ROOT)/target/common $(CONFIG_CFLAGS)
TGT_LDFLAGS :=

COMMON_SRCS := \
	target/common/libgdn_geom.c \
	target/common/libgdn_dyn.c  \
	target/common/libgdn_ctl.c

BINS := gplant gctl gsup gobs gproxy gattack

.PHONY: all host-tests target clean dirs

all: host-tests

dirs:
	@mkdir -p $(BUILD) $(HOSTBUILD)

host-tests: dirs
	$(CC_HOST) $(HOST_CFLAGS) tests/host/test_geom.c target/common/libgdn_geom.c -lm -o $(HOSTBUILD)/test_geom
	$(CC_HOST) $(HOST_CFLAGS) tests/host/test_dyn.c  target/common/libgdn_geom.c target/common/libgdn_dyn.c target/common/libgdn_ctl.c -lm -o $(HOSTBUILD)/test_dyn
	$(HOSTBUILD)/test_geom
	$(HOSTBUILD)/test_dyn

# Cross-compile is driven by scripts/dev/build_target_make.sh which runs
# `orb -m qnx` + `qcc -Vgcc_ntoaarch64le`. The Makefile emits a stamp file so
# `make target` can be re-driven incrementally once the TCB builds exist.
target: dirs
	@echo "== Cross-compile is handled by scripts/dev/build_target_make.sh =="
	@echo "   Example:   bash scripts/dev/build_target_make.sh $(CONFIG)"

clean:
	rm -rf build build-host
