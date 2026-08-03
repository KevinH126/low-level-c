#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include "mymalloc.h"

int main(int argc, char **argv) {
    srand(42);
    struct timeval start, end;

    // Task 1: malloc and immediately free a 1-byte object, 120 times
    gettimeofday(&start, NULL);
    for (int i = 0; i < 50; i++) {
        for(int j = 0; j < 120; j++) {
            void *ptr = malloc(1);
            free(ptr);
        }
    }
    gettimeofday(&end, NULL);

    double elapsed = (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_usec - start.tv_usec);
    printf("Task 1: %.2f us avg\n", elapsed / 50);


    // Task 2: malloc 120 1-byte objects, then free all of them
    gettimeofday(&start, NULL);
    for (int i = 0; i < 50; i++) {
        char *ptrs[120];
        for (int j = 0; j < 120; j++) {
            ptrs[j] = malloc(1);
        }
        for (int j = 0; j < 120; j++) {
            free(ptrs[j]);
        }
    }
    gettimeofday(&end, NULL);

    elapsed = (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_usec - start.tv_usec);
    printf("Task 2: %.2f us avg\n", elapsed / 50);

    // Task 3: Randomly choose between allocating and freeing until 120 allocations have been made, then free the rest
    gettimeofday(&start, NULL);
    for (int i = 0; i < 50; i++) {
        char *ptrs[120];
        int count = 0;
        int total = 0;

        while (total < 120) {
            if (count == 0 || (rand() % 2 == 0 && total < 120)) {
                ptrs[count] = malloc(1);
                count++;
                total++;
            } else {
                int idx = rand() % count;
                free(ptrs[idx]);
                ptrs[idx] = ptrs[count - 1];
                count--;
            }
        }

        for (int j = 0; j < count; j++) {
            free(ptrs[j]);
        }
    }
    gettimeofday(&end, NULL);

    elapsed = (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_usec - start.tv_usec);
    printf("Task 3: %.2f us avg\n", elapsed / 50);


    //Task 4: Allocate 120 random-sized objects (1-16 bytes), then free them in shuffled order
    gettimeofday(&start, NULL);
    for (int i = 0; i < 50; i++) {
        char *ptrs[120];
        for (int j = 0; j < 120; j++) {
            ptrs[j] = malloc((rand() % 16) + 1);
        }

        for (int j = 119; j > 0; j--) {
            int k = rand() % (j + 1);
            char *tmp = ptrs[j];
            ptrs[j] = ptrs[k];
            ptrs[k] = tmp;
        }

        for (int j = 0; j < 120; j++) {
            free(ptrs[j]);
        }
    }
    gettimeofday(&end, NULL);

    elapsed = (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_usec - start.tv_usec);
    printf("Task 4: %.2f us avg\n", elapsed / 50);

    // Task 5: LIFO stack simulation — push (malloc) random-sized objects, randomly pop 0-2 items after each push, until 120 allocations done
    gettimeofday(&start, NULL);
    for (int i = 0; i < 50; i++) {
        char *stack[120];
        int top = 0;
        int total = 0;

        while (total < 120) {
            stack[top] = malloc((rand() % 16) + 1);
            top++;
            total++;

            int pops = rand() % 3;
            while (pops > 0 && top > 0) {
                top--;
                free(stack[top]);
                pops--;
            }
        }

        while (top > 0) {
            top--;
            free(stack[top]);
        }
    }
    gettimeofday(&end, NULL);
    elapsed = (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_usec - start.tv_usec);
    printf("Task 5: %.2f us avg\n", elapsed / 50);

    return EXIT_SUCCESS;
}