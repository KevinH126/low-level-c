CC = gcc
CFLAGS = -std=c99 -Wall -Wvla -g

all: memgrind

memgrind: memgrind.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o memgrind memgrind.c mymalloc.c

memtest: memtest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o memtest memtest.c mymalloc.c

test_double_free: doublefreetest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o doublefreetest doublefreetest.c mymalloc.c

test_invalid_free: invalidpointertest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o invalidpointertest invalidpointertest.c mymalloc.c

test_free_offset: offsetpointertest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o offsetpointertest offsetpointertest.c mymalloc.c

test_coalesce: coalescingtest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o coalescingtest coalescingtest.c mymalloc.c

test_reuse: reusetest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o reusetest reusetest.c mymalloc.c

test_leak: leaktest.c mymalloc.c mymalloc.h
	$(CC) $(CFLAGS) -o leaktest leaktest.c mymalloc.c

clean:
	rm -f memgrind memtest doublefreetest invalidpointertest offsetpointertest coalescingtest reusetest leaktest