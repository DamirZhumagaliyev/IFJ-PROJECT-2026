CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
SRC = src/common.c src/scanner.c src/ast.c src/expression.c src/parser.c src/bst.c src/symtable.c src/semantic.c src/generator.c src/main.c 
LIBSRC = src/common.c src/scanner.c src/ast.c src/expression.c src/parser.c src/bst.c src/symtable.c src/semantic.c src/generator.c

all: ifj26

ifj26: $(SRC) src/utils.h
	$(CC) $(CFLAGS) $(SRC) -o $@

clean:
	rm -f ifj26 ifj26.exe

.PHONY: all test clean
