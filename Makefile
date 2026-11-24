# Project: VUT-FIT-IFJ-2026
# Created by: Herbert Gech 


# base flags
CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
LDFLAGS ?=

# Binary output executable name
TARGET = ifj26

# Source files
SRC_DIR = src
SRCS = $(wildcard $(SRC_DIR)/*.c)
OBJS = $(SRCS:.c=.o)
DEPS = $(SRCS:.c=.d)

# Submission packaging settings
LOGIN ?= x264294
ZIP_NAME = $(LOGIN).zip

# default interpreter for Merlin
IC26INT ?= ic26int


# Main build targets
.PHONY: all build debug clean run test check build-check pack

all: build

build: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# compile individual .c files to .o
$(SRC_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# DEBUG macro
debug: CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g -O0 -DDEBUG
debug: clean $(TARGET)


# Static analysis and memory checks
check:
	@echo "Static analysis (cppcheck)"

	@if command -v cppcheck >/dev/null 2>&1; then \
		cppcheck --std=c11 --enable=all --suppress=missingIncludeSystem \
		         --inconclusive --error-exitcode=1 $(SRC_DIR)/; \
	else \
		echo "WARNING: cppcheck is not installed, skipping."; \
	fi

	@echo "Memory leaks check (Valgrind)"

	@if [ -f "$(TARGET)" ] && command -v valgrind >/dev/null 2>&1; then \
		if [ -f "examples/factorial.scala" ]; then \
			valgrind --leak-check=full --track-origins=yes --error-exitcode=1 \
			         ./$(TARGET) < examples/factorial.scala > /dev/null 2> valgrind.log; \
			echo "No memory leaks detected."; \
			rm -f valgrind.log; \
		fi \
	else \
		echo "Valgrind is not available or binary '$(TARGET)' has not been built yet."; \
	fi

build-check: check build

# Testing
test: build
	@echo "Running compiler test suite"
	@bash ./tests/run_tests "./$(TARGET)"

# Run target with sample input
run: $(TARGET)
	@if [ -f "examples/simple_print.scala" ]; then \
		./$(TARGET) < examples/simple_print.scala > output.code; \
		if command -v $(IC26INT) >/dev/null 2>&1; then \
			$(IC26INT) output.code; \
		elif [ -f "./ic26int" ]; then \
			./ic26int output.code; \
		else \
			echo "Code generated in 'output.code'. Interpreter '$(IC26INT)' not found in PATH."; \
		fi \
	fi

# Clean generated artifacts
clean:
	rm -f $(TARGET) $(TARGET).exe
	rm -f $(SRC_DIR)/*.o $(SRC_DIR)/*.d
	rm -f output.code errors.log valgrind.log
	rm -f *.zip
	rm -rf pack_temp

# Silently include generated dependencies and external tests if present
-include $(DEPS)
-include tests/tests.mk
