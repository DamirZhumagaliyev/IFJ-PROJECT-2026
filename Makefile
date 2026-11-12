CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
SRC = src/common.c src/scanner.c src/ast.c src/expression.c src/parser.c src/bst.c src/symtable.c src/semantic.c src/generator.c src/main.c 
LIBSRC = src/common.c src/scanner.c src/ast.c src/expression.c src/parser.c src/bst.c src/symtable.c src/semantic.c src/generator.c

all: ifj26

ifj26: $(SRC) src/utils.h
	$(CC) $(CFLAGS) $(SRC) -o $@

run: ifj26
	./ifj26 < examples/simple_print.scala > output.code
	./ic26int-windows-x86_64.exe output.code

pack:
	rm -f ifj26-source.zip
	zip -r ifj26-source.zip src Makefile README.md LICENSE examples

clean:
	rm -f ifj26 ifj26.exe

.PHONY: all test clean

include tests/tests.mk
