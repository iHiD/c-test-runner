#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>

#include "maze.h"

int main(void)
{
   printf("one %d\n", 1);
   printf("two %s\n",
          "lines");
   puts("a\ttab");
   putchar('!');
   fprintf(stdout, "to stdout\n");
   fprintf(stderr, "to stderr\n");
   fputs("back\\slash\n", stdout);
   fwrite("written\n", 1, strlen("written\n"), stdout);
   move(); printf("after move\n");
   FILE *out = fdopen(1, "w");
   fputs("plain\n", out);
   fflush(out);
   return 0;
}
