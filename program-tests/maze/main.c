#include <stdio.h>

#include "maze.h"

int main(void)
{
   move();
   turn_left();
   if (can_move()) {
      move();
   }
   printf("Finished\n");
   return 0;
}
