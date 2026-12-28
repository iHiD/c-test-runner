// bin/build-program.sh puts this header at the top of a copy of main.c,
// and bin/trace_lines.py inserts the calls below into the copy without moving any line.
// For example, line 13's `int x = walk(2);` becomes
// `__worlds_line(__worlds_frame, 13); int x = walk(2); __worlds_set(13, "x", x);`.

// Each call of one of the student's functions gets its own number,
// so a line that runs again in another call is announced again.
int __worlds_enter(void);
void __worlds_line(int frame, int line);

void __worlds_bool(int frame, int line, const char *name, int value, unsigned long size, const void *at);
void __worlds_char(int frame, int line, const char *name, int value, unsigned long size, const void *at);
void __worlds_signed(int frame, int line, const char *name, long long value, unsigned long size, const void *at);
void __worlds_unsigned(int frame, int line, const char *name, unsigned long long value, unsigned long size, const void *at);
void __worlds_double(int frame, int line, const char *name, double value, unsigned long size, const void *at);
void __worlds_long_double(int frame, int line, const char *name, long double value, unsigned long size, const void *at);
void __worlds_string(int frame, int line, const char *name, const char *value, unsigned long size, const void *at);
void __worlds_ints(int frame, int line, const char *name, const int *value, unsigned long size, const void *at);
void __worlds_doubles(int frame, int line, const char *name, const double *value, unsigned long size, const void *at);
void __worlds_other(int frame, int line, const char *name, ...);

// The compiler picks the function from the variable's type, so the rewriter needs no types.
// A variable of any other type (a struct, or a pointer to anything but char) is left out.
// The size and the address tell an array from a pointer, because an array's address is its value.
#define __worlds_set(line, name, x) (__extension__ _Generic((x), \
   _Bool: __worlds_bool, \
   char: __worlds_char, \
   signed char: __worlds_signed, short: __worlds_signed, int: __worlds_signed, \
   long: __worlds_signed, long long: __worlds_signed, \
   unsigned char: __worlds_unsigned, unsigned short: __worlds_unsigned, unsigned int: __worlds_unsigned, \
   unsigned long: __worlds_unsigned, unsigned long long: __worlds_unsigned, \
   float: __worlds_double, double: __worlds_double, long double: __worlds_long_double, \
   char *: __worlds_string, const char *: __worlds_string, \
   int *: __worlds_ints, const int *: __worlds_ints, \
   double *: __worlds_doubles, const double *: __worlds_doubles, \
   default: __worlds_other)(__worlds_frame, line, name, (x), sizeof(x), (const void *)&(x)))
