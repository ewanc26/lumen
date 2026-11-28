CC ?= cc
CFLAGS ?= -g -Wall -Wextra -O2 -std=c11

ROOT := $(CURDIR)/..
CJSON_DIR := $(ROOT)/external/wolfram/build-wiiu/_deps/cjson-src
CJSON_SRC := $(CJSON_DIR)/cJSON.c

SOURCES := test_all.c \
           $(ROOT)/src/api/models.c \
           $(ROOT)/src/api/parse.c \
           $(ROOT)/src/playback/hls.c \
           $(ROOT)/src/storage/settings.c \
           $(CJSON_SRC)

INCLUDES := -I$(ROOT)/src -I$(CJSON_DIR)
TARGET := test_all

.PHONY: all check clean
all: $(TARGET)

$(TARGET): $(SOURCES)
	@if [ ! -f "$(CJSON_SRC)" ]; then \
		echo "tests: pinned Wolfram cJSON source missing; run ./tools/setup-wolfram.sh" >&2; \
		exit 1; \
	fi
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SOURCES)

check: $(TARGET)
	./$(TARGET)
	@command -v python3 >/dev/null || { echo "tests: python3 is required for the log redaction check" >&2; exit 1; }
	python3 -I check_log_redaction.py $(ROOT)/src
	python3 -I check_cacert_expiry.py $(ROOT)/romfs/cacert.pem

clean:
	rm -f $(TARGET)
