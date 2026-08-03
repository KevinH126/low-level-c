#include <stdio.h>
#include <stdlib.h>
#include "mymalloc.h"

int main(void) {
    char *ptr = malloc(16);
    free(ptr);
    free(ptr); // double free, should print error and exit with status 2
    printf("FAIL: double free was not detected\n");
    return 0;
}