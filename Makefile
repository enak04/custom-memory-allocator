CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -O2 -g
LDFLAGS := -pthread

all: demo test_allocator

allocator.o: allocator.c allocator.h
	$(CC) $(CFLAGS) -c allocator.c -o allocator.o

demo.o: demo.c allocator.h
	$(CC) $(CFLAGS) -c demo.c -o demo.o

tests/test_allocator.o: tests/test_allocator.c allocator.h
	$(CC) $(CFLAGS) -c tests/test_allocator.c -o tests/test_allocator.o

demo: allocator.o demo.o
	$(CC) allocator.o demo.o $(LDFLAGS) -o demo

test_allocator: allocator.o tests/test_allocator.o
	$(CC) allocator.o tests/test_allocator.o $(LDFLAGS) -o test_allocator

test: test_allocator
	./test_allocator

clean:
	rm -f *.o demo test_allocator tests/*.o

.PHONY: all test clean
