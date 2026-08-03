CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -pedantic -g
LDFLAGS = -lm

compare: compare.c
	$(CC) $(CFLAGS) -o compare compare.c $(LDFLAGS)

clean:
	rm -f compare

.PHONY: clean
