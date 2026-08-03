#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mymalloc.h"

#define OBJECTS 64
#define OBJSIZE ((4096 / OBJECTS) - 8)

int main(void) {
    char *obj[OBJECTS];
    int i, j, errors = 0;

    // fill the heap
    for (i = 0; i < OBJECTS; i++) {
        obj[i] = malloc(OBJSIZE);
        if (obj[i] == NULL) {
            printf("FAIL: round 1, could not allocate object %d\n", i);
            return EXIT_FAILURE;
        }
    }

    // free everything
    for (i = 0; i < OBJECTS; i++) {
        free(obj[i]);
    }

    // fill the heap again with different data
    for (i = 0; i < OBJECTS; i++) {
        obj[i] = malloc(OBJSIZE);
        if (obj[i] == NULL) {
            printf("FAIL: round 2, could not allocate object %d\n", i);
            return EXIT_FAILURE;
        }
        memset(obj[i], i, OBJSIZE);
    }

    // verify data
    for (i = 0; i < OBJECTS; i++) {
        for (j = 0; j < OBJSIZE; j++) {
            if (obj[i][j] != (char)i) {
                errors++;
            }
        }
    }

    for (i = 0; i < OBJECTS; i++) {
        free(obj[i]);
    }

    if (errors == 0)
        printf("PASS: free releases memory for reuse\n");
    else
        printf("FAIL: %d incorrect bytes\n", errors);

    return (errors == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}