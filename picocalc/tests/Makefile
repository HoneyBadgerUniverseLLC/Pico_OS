#
# Host tests for pure logic and the FAT driver with an in-memory SD card.
#
# These compile with the system C compiler, not the ARM toolchain, so they
# run quickly in CI and locally without hardware or the Pico SDK.
#

CC ?= cc
SANITIZE ?= 1

CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Wshadow -Wundef -Werror
# Expose strtok_r when compiling the host suite in strict C11 mode.
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -I../src -I. -Istubs

ifeq ($(SANITIZE),1)
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif

SRC_DIR := ../src
SOURCES := \
	$(SRC_DIR)/apps/app_documents.c \
	$(SRC_DIR)/apps/app_shared.c \
	$(SRC_DIR)/apps/app_productivity.c \
	$(SRC_DIR)/apps/app_editor.c \
	$(SRC_DIR)/apps/app_system.c \
	$(SRC_DIR)/apps/app_pilot.c \
	$(SRC_DIR)/apps/app_langs.c \
	$(SRC_DIR)/apps/app_tools.c \
	$(SRC_DIR)/apps/app_games.c \
	$(SRC_DIR)/core/expr.c \
	$(SRC_DIR)/core/shell_parse.c \
	$(SRC_DIR)/core/path_util.c \
	$(SRC_DIR)/core/fatname.c \
	$(SRC_DIR)/core/simple_re.c \
	$(SRC_DIR)/core/glob.c \
	$(SRC_DIR)/core/textutil.c \
	$(SRC_DIR)/core/history.c \
	$(SRC_DIR)/core/datetime.c \
	$(SRC_DIR)/core/clockface.c \
	$(SRC_DIR)/core/organizer.c \
	$(SRC_DIR)/core/sprite.c \
	$(SRC_DIR)/core/source_split.c \
	$(SRC_DIR)/core/json.c \
	$(SRC_DIR)/core/sha256.c \
	$(SRC_DIR)/core/hb_life.c \
	$(SRC_DIR)/core/mpkg.c \
	$(SRC_DIR)/core/theme_file.c \
	$(SRC_DIR)/core/mapp_image.c \
	$(SRC_DIR)/core/filehash.c \
	$(SRC_DIR)/core/gfx.c \
	$(SRC_DIR)/core/mixer.c \
	$(SRC_DIR)/core/launcher.c \
	$(SRC_DIR)/core/onboarding.c \
	$(SRC_DIR)/core/pinmap.c \
	$(SRC_DIR)/core/vt100.c \
	$(SRC_DIR)/core/xmodem.c \
	$(SRC_DIR)/core/i2cdetect.c \
	$(SRC_DIR)/core/kbd_core.c \
	$(SRC_DIR)/core/sd_core.c \
	$(SRC_DIR)/core/volume.c \
	$(SRC_DIR)/core/workbench.c \
	$(SRC_DIR)/core/runstats.c \
	$(SRC_DIR)/core/jobs.c \
	$(SRC_DIR)/core/recovery_log.c \
	$(SRC_DIR)/ui/ui.c \
	$(SRC_DIR)/fat.c \
	$(SRC_DIR)/core/lfn.c \
	$(SRC_DIR)/ramdisk.c \
	$(SRC_DIR)/pipe.c

TEST_SOURCES := $(wildcard test_*.c)
# Shared support code (mocks). Not a test suite on its own.
SUPPORT_SOURCES := $(wildcard mock_*.c)
BIN := build/run_tests

.PHONY: all run clean

all: run

$(BIN): $(SOURCES) $(TEST_SOURCES) $(SUPPORT_SOURCES) test_util.h $(SRC_DIR)/net_readline_impl.h $(SRC_DIR)/core/legacy_text.h $(SRC_DIR)/core/organizer.h test_sd.h mock_apps.h mock_lcd.h stubs/pico/stdlib.h stubs/hardware/watchdog.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) $(TEST_SOURCES) $(SUPPORT_SOURCES) -o $@ $(LDFLAGS)

run: $(BIN)
	./$(BIN)

clean:
	rm -rf build
