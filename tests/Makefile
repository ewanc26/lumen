CC ?= cc
CFLAGS ?= -g -Wall -Wextra -O2 -std=c11 -DLUMEN_DEBUG_LOG=1

ROOT := $(CURDIR)/..
CJSON_DIR := $(ROOT)/external/wolfram/build-wiiu/_deps/cjson-src
CJSON_SRC := $(CJSON_DIR)/cJSON.c

SOURCES := test_all.c \
           $(ROOT)/src/app/list_view.c \
           $(ROOT)/src/app/refresh.c \
           $(ROOT)/src/app/request_match.c \
           $(ROOT)/src/api/models.c \
           $(ROOT)/src/api/number_limits.c \
           $(ROOT)/src/api/parse.c \
           $(ROOT)/src/api/range_limits.c \
           $(ROOT)/src/api/urls.c \
           $(ROOT)/src/input/controller_state.c \
           $(ROOT)/src/input/input_state.c \
           $(ROOT)/src/net/body_share.c \
           $(ROOT)/src/net/image_fit.c \
           $(ROOT)/src/net/image_limits.c \
           $(ROOT)/src/net/image_retry.c \
           $(ROOT)/src/net/image_slots.c \
           $(ROOT)/src/playback/hls.c \
           $(ROOT)/src/playback/media_key.c \
           $(ROOT)/src/playback/nv12.c \
           $(ROOT)/src/playback/retry.c \
           $(ROOT)/src/playback/token_refresh.c \
           $(ROOT)/src/storage/settings.c \
           $(ROOT)/src/util/log_limits.c \
           $(ROOT)/src/util/rng_stream.c \
           $(ROOT)/src/util/seed_store.c \
           $(ROOT)/src/util/redact.c \
           $(ROOT)/src/ui/duration.c \
           $(ROOT)/src/ui/layout.c \
           $(ROOT)/src/ui/text_cache_policy.c \
           $(CJSON_SRC)

HEADERS := $(sort $(wildcard $(ROOT)/src/*.h) $(wildcard $(ROOT)/src/*/*.h) \
                  $(CJSON_DIR)/cJSON.h)

INCLUDES := -I$(ROOT)/src -I$(CJSON_DIR)
TARGET := test_all

.PHONY: all check clean
all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	@if [ ! -f "$(CJSON_SRC)" ]; then \
		echo "tests: pinned Wolfram cJSON source missing; run ./tools/setup-wolfram.sh" >&2; \
		exit 1; \
	fi
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SOURCES)

check: $(TARGET)
	./$(TARGET)
	@command -v python3 >/dev/null || { echo "tests: python3 is required for the log redaction check" >&2; exit 1; }
	python3 -I check_release_script.py
	python3 -I check_log_redaction.py $(ROOT)/src
	python3 -I check_cacert_expiry.py $(ROOT)/romfs/cacert.pem
	python3 -I check_cacert_cadence.py $(ROOT)/romfs/cacert.refreshed
	python3 -I check_packaging.py

clean:
	rm -f $(TARGET)
