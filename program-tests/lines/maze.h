#pragma once

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "interop.h"

// Each function is a macro, so that __LINE__ is the line of the code that calls it.

// void move(void)
#define move() ((void)exec_interop("move", __LINE__, ""))

// void turn_left(void)
#define turn_left() ((void)exec_interop("turn_left", __LINE__, ""))

// void turn_right(void)
#define turn_right() ((void)exec_interop("turn_right", __LINE__, ""))

// bool can_move(void)
#define can_move() (strcmp(exec_interop("can_move", __LINE__, ""), "true") == 0)

// bool can_turn_left(void)
#define can_turn_left() (strcmp(exec_interop("can_turn_left", __LINE__, ""), "true") == 0)

// bool can_turn_right(void)
#define can_turn_right() (strcmp(exec_interop("can_turn_right", __LINE__, ""), "true") == 0)
