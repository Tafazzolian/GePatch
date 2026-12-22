# Build: ./build.sh (native PSPDEV if psp-config is on PATH, else Docker).
TARGET = ge_patch_dev
OBJS = main.o gu.o exports.o

CFLAGS = -O3 -Os -G0 -Wall -fshort-wchar -fno-pic -mno-check-zero-division
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

BUILD_PRX = 1
PRX_EXPORTS = exports.exp

USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1

LIBS = -lpspsystemctrl_kernel

ifeq ($(filter test,$(MAKECMDGOALS)),)
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak
endif

# Host unit tests for scale.h and x1.h (any C compiler, no PSPSDK needed).
HOST_CC ?= cc
.PHONY: test
test:
	@mkdir -p build-host
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -O1 -I. tests/test_scale.c -o build-host/test_scale
	./build-host/test_scale
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -O1 -I. tests/test_x1.c -o build-host/test_x1 -lm
	./build-host/test_x1
