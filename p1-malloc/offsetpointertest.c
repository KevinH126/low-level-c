#include <stdio.h>
#include <stdlib.h>
#include "mymalloc.h"

int main(void) {
    int *p = malloc(sizeof(int)*2);
    free(p+1); // invalid pointer, should print error and exit with status 2
    printf("FAIL: offset pointer was not detected\n");
    return 0;
}