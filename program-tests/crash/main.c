#include <stddef.h>

#include "maze.h"

int first(const int *steps)
{
   return steps[0];
}

int count(const int *steps)
{
   return first(steps) + 1;
}

int main(void)
{
   move();
   return count(NULL);
}
