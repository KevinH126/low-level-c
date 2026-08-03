#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mymalloc.h"

int main(void) {
    char *ptrs[256];
    int i;

    for (i = 0; i < 256; i++) {
        ptrs[i] = malloc(8);
        if (ptrs[i] == NULL) break;
    }
    int count = i;

    for (i = 0; i < count; i++) {
        free(ptrs[i]);
    }

    char *big = malloc(4000);
    if (big == NULL) {
        printf("FAIL: coalescing did not work\n");
        return EXIT_FAILURE;
    }

    printf("PASS: coalescing works\n");
    free(big);
    return EXIT_SUCCESS;
}