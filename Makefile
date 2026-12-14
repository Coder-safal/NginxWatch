CXX ?= g++
CPPFLAGS ?=
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -Wpedantic
LDFLAGS ?=

# Optional local headers for machines without the system development package.
LOCAL_CURL_HEADER := $(firstword $(wildcard .deps/curl/usr/include/*/curl/curl.h .deps/curl/usr/include/curl/curl.h))
ifneq ($(LOCAL_CURL_HEADER),)
CURL_CPPFLAGS := -I$(patsubst %/curl/curl.h,%,$(LOCAL_CURL_HEADER))
CURL_LDLIBS := -l:libcurl.so.4
else
CURL_LDLIBS := -lcurl
endif
LDLIBS ?= $(CURL_LDLIBS) -pthread

BUILD ?= build

SOURCES := $(wildcard src/*/*.cpp) src/main.cpp
OBJECTS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SOURCES))
LIB_OBJECTS := $(filter-out $(BUILD)/main.o,$(OBJECTS))
DEPS := $(OBJECTS:.o=.d) $(BUILD)/unit.d

.PHONY: all test clean local-deps sanitize valgrind lint
all: $(BUILD)/nginxwatch

local-deps:
	bash scripts/setup-local-curl.sh

$(BUILD)/%.o: src/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CURL_CPPFLAGS) -Iinclude $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/nginxwatch: $(OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(LDLIBS)

$(BUILD)/unit.o: tests/unit.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CURL_CPPFLAGS) -Iinclude $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/unit_tests: $(BUILD)/unit.o $(LIB_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(LDLIBS)

test: $(BUILD)/nginxwatch $(BUILD)/unit_tests
	./$(BUILD)/unit_tests
	python3 tests/integration.py ./$(BUILD)/nginxwatch

# AddressSanitizer and UndefinedBehaviorSanitizer build in build-sanitize/, running all tests.
SANITIZE_FLAGS := -O1 -g -std=c++17 -Wall -Wextra -Wpedantic -fno-omit-frame-pointer \
	-fsanitize=address,undefined -fno-sanitize-recover=all
sanitize:
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1 \
		$(MAKE) BUILD=build-sanitize CXXFLAGS="$(SANITIZE_FLAGS)" test

# Memory checking of the unit tests and of one --once run against a local fixture.
valgrind: $(BUILD)/nginxwatch $(BUILD)/unit_tests
	valgrind --error-exitcode=99 --leak-check=full --errors-for-leak-kinds=definite,indirect \
		./$(BUILD)/unit_tests
	bash scripts/valgrind-once.sh ./$(BUILD)/nginxwatch

lint:
	cppcheck --enable=warning,performance,portability --std=c++17 --error-exitcode=1 \
		--inline-suppr --quiet -Iinclude src tests
	shellcheck scripts/*.sh

clean:
	rm -rf build build-sanitize

-include $(DEPS)
