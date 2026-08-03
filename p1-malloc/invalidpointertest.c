#include <stdio.h>
#include <stdlib.h>
#include "mymalloc.h"

int main(void) {
    int x;
    free(&x); // invalid pointer, should print error and exit with status 2
    printf("FAIL: invalid pointer was not detected\n");
    return 0;
}