# Makefile for Calculator 9 — IR + VM + Code Generator pipeline
#
# Build targets:
#   make          — build the calculator executable
#   make clean    — remove all build artefacts
#   make test     — build and run the test suite
#   make run      — build and start the interactive calculator

CC     = gcc
CFLAGS = -Wall -Wextra -std=c99 -pedantic -O2 -I include

SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin

# All source files that make up the calculator
SOURCES = \
    $(SRC_DIR)/lexer.c        \
    $(SRC_DIR)/ast.c          \
    $(SRC_DIR)/parser.c       \
    $(SRC_DIR)/semantic.c     \
    $(SRC_DIR)/symbol_table.c \
    $(SRC_DIR)/ir.c           \
    $(SRC_DIR)/vm.c           \
    $(SRC_DIR)/codegen.c      \
    $(SRC_DIR)/main.c

OBJECTS = $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SOURCES))
TARGET  = $(BIN_DIR)/calculator9

# ── Default target ─────────────────────────────────────────────────────────
all: directories $(TARGET)
	@echo ""
	@echo ""
	@echo "✓ Build complete: $(TARGET)"

# ── Create output directories ──────────────────────────────────────────────
directories:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR)

# ── Link the final executable ──────────────────────────────────────────────
$(TARGET): $(OBJECTS)
	@echo "Linking $(TARGET)..."
	$(CC) $(CFLAGS) $(OBJECTS) -o $(TARGET) -lm

# ── Compile each .c file to a .o file ──────────────────────────────────────
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	@echo "Compiling $<..."
	$(CC) $(CFLAGS) -c $< -o $@

# ── Run the test suite ─────────────────────────────────────────────────────
test: all
	@echo ""
	@echo "Running test suite..."
	@echo ""
	$(TARGET) --test

# ── Start interactive mode ─────────────────────────────────────────────────
run: all
	@echo ""
	$(TARGET)

# ── Remove all build artefacts ─────────────────────────────────────────────
clean:
	@echo "Cleaning..."
	rm -rf $(OBJ_DIR) $(BIN_DIR)
	@echo "✓ Clean complete"

.PHONY: all directories test run clean
