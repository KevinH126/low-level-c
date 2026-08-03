#include <stdio.h>
#include <stdlib.h>
#include "mymalloc.h"

int main(void) {
    malloc(100);
    malloc(200);
    malloc(50);

    printf("Intentionally leaking 3 objects. Expect leak report on stderr.\n");
    return EXIT_SUCCESS;
}