#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "maze.h"

#define STEPS 3

typedef struct { int x, y; } point;

static int total;

static void bump(int *value) { *value += 1; }

int walk(int steps)
{
   int done = 0;
   for (int i = 0; i < steps; i++)
      done++;
   return done;
}

int main(void)
{
   int x = walk(2);
   double half = x / 2.0;
   if (x > 1) x = 0; else
      x = 5;
   const char *name = "bob";
   char letter = 'q';
   bool ok = true;
   int numbers[3] = {1, 2, 3};
   numbers[1] = 20;
   point p = {1, 2};
   p.x = 5;
   char buffer[16];
   strcpy(buffer, "hi\tthere");
   bump(&x);
   total += STEPS;
   while (can_move())
      move();
   int n = 0;
   do {
      n++;
   } while (n < 2);
   switch (n) {
   case 2:
      x = 7;
      break;
   default:
      x = 8;
   }
   for (;;) { break; }
   printf("%s %g %d %c %d %d\n", name, half, x, letter, ok, p.x);
   return 0;
}
