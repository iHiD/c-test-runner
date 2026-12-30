// Linked into every program that bin/build-program.sh builds with line tracing.
// It receives the calls that bin/trace_lines.py inserts into a copy of main.c.
// Each line is sent to the caller as @line_started when it starts, and each variable
// a line set as @variable_changed after it, on the pipe that carries the program's calls.
// Each event is written straight away, and exec_interop flushes each call, so the caller
// reads lines, changes and calls in the order they happened, even if the program crashes.

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LINE_LIMIT 10000
#define VALUE_LIMIT 100
#define ARRAY_LIMIT 20
#define SEEN_SLOTS 4096

static int calls = -2;
static int stopped;
static int lines;
static int frames;
static int last_frame = -1;
static int last_line = -1;

// The last value sent for each variable of each call, so a value that hasn't changed isn't sent again.
// Two variables that share a slot each push the other out, which only means a value is sent again.
static struct {
   uint64_t variable;
   uint64_t value;
} seen[SEEN_SLOTS];

static uint64_t hash(uint64_t start, const char *data, size_t length)
{
   uint64_t h = start ^ 14695981039346656037ULL;
   for (size_t i = 0; i < length; i++) {
      h ^= (unsigned char)data[i];
      h *= 1099511628211ULL;
   }
   return h | 1;
}

static int open_calls(void)
{
   if (calls == -2) {
      const char *path = getenv("INTEROP_CALLS");
      calls = path ? open(path, O_WRONLY | O_CLOEXEC) : -1;
   }
   return calls;
}

static void write_all(const char *data, size_t length)
{
   while (length > 0) {
      ssize_t written = write(calls, data, length);
      if (written < 0 && errno == EINTR)
         continue;
      if (written <= 0)
         return;
      data += written;
      length -= (size_t)written;
   }
}

int __worlds_enter(void)
{
   return frames++;
}

void __worlds_line(int frame, int line)
{
   if (stopped || open_calls() < 0)
      return;
   // Several statements on one line, such as a one-line if, are one run of that line.
   if (frame == last_frame && line == last_line)
      return;
   last_frame = frame;
   last_line = line;

   char event[48];
   int length;
   if (++lines > LINE_LIMIT) {
      stopped = 1;
      length = snprintf(event, sizeof event, "@lines_stopped\t%d\n", line);
   } else {
      length = snprintf(event, sizeof event, "@line_started\t%d\n", line);
   }
   write_all(event, (size_t)length);
}

// A growing piece of text for one event, which stops growing once it is too long to be useful.
struct text {
   char data[1024];
   size_t length;
};

static void add(struct text *text, const char *data, size_t length)
{
   size_t room = sizeof text->data - 1 - text->length;
   if (length > room)
      length = room;
   memcpy(text->data + text->length, data, length);
   text->length += length;
}

static void add_format(struct text *text, const char *format, ...)
{
   char part[64];
   va_list args;
   va_start(args, format);
   int length = vsnprintf(part, sizeof part, format, args);
   va_end(args);
   if (length > 0)
      add(text, part, (size_t)length < sizeof part ? (size_t)length : sizeof part - 1);
}

// Adds a character as C writes it in a string or a character literal.
static void add_escaped(struct text *text, char c, char quote)
{
   switch (c) {
   case '\n': add(text, "\\n", 2); break;
   case '\t': add(text, "\\t", 2); break;
   case '\r': add(text, "\\r", 2); break;
   case '\0': add(text, "\\0", 2); break;
   case '\\': add(text, "\\\\", 2); break;
   default:
      if (c == quote)
         add(text, "\\", 1);
      add(text, &c, 1);
   }
}

static void add_double(struct text *text, double value)
{
   // The shortest form that reads back as the same number, so 0.1 shows as 0.1.
   char part[40];
   for (int digits = 1; digits <= 17; digits++) {
      snprintf(part, sizeof part, "%.*g", digits, value);
      if (strtod(part, NULL) == value)
         break;
   }
   add(text, part, strlen(part));
}

// Sends the change, unless this variable already had this value in this call.
static void send(int frame, int line, const char *name, struct text *value)
{
   if (stopped || open_calls() < 0)
      return;
   size_t name_length = strlen(name);
   uint64_t variable = hash((uint64_t)frame, name, name_length);
   uint64_t value_hash = hash(0, value->data, value->length);
   size_t slot = (size_t)(variable % SEEN_SLOTS);
   if (seen[slot].variable == variable && seen[slot].value == value_hash)
      return;
   seen[slot].variable = variable;
   seen[slot].value = value_hash;

   // The fields are escaped for the pipe, as the caller expects.
   struct text event = {.length = 0};
   add_format(&event, "@variable_changed\t%d\t", line);
   add(&event, name, name_length);
   add(&event, "\t", 1);
   for (size_t i = 0; i < value->length; i++) {
      char c = value->data[i];
      switch (c) {
      case '\t': add(&event, "\\t", 2); break;
      case '\n': add(&event, "\\n", 2); break;
      case '\r': add(&event, "\\r", 2); break;
      case '\\': add(&event, "\\\\", 2); break;
      default: add(&event, &c, 1);
      }
   }
   event.data[event.length++] = '\n';
   write_all(event.data, event.length);
}

void __worlds_bool(int frame, int line, const char *name, int value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add_format(&text, "%s", value ? "true" : "false");
   send(frame, line, name, &text);
}

void __worlds_char(int frame, int line, const char *name, int value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add(&text, "'", 1);
   add_escaped(&text, (char)value, '\'');
   add(&text, "'", 1);
   send(frame, line, name, &text);
}

void __worlds_signed(int frame, int line, const char *name, long long value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add_format(&text, "%lld", value);
   send(frame, line, name, &text);
}

void __worlds_unsigned(int frame, int line, const char *name, unsigned long long value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add_format(&text, "%llu", value);
   send(frame, line, name, &text);
}

void __worlds_double(int frame, int line, const char *name, double value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add_double(&text, value);
   send(frame, line, name, &text);
}

void __worlds_long_double(int frame, int line, const char *name, long double value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   (void)size, (void)at;
   struct text text = {.length = 0};
   add_format(&text, "%Lg", value);
   send(frame, line, name, &text);
}

void __worlds_string(int frame, int line, const char *name, const char *value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   struct text text = {.length = 0};
   if (!value) {
      add(&text, "NULL", 4);
      send(frame, line, name, &text);
      return;
   }
   // An array is read no further than its end. A pointer is read until the string ends or is too long to show.
   size_t limit = (const void *)value == at ? size : VALUE_LIMIT + 1;
   size_t length = strnlen(value, limit < VALUE_LIMIT + 1 ? limit : VALUE_LIMIT + 1);
   add(&text, "\"", 1);
   for (size_t i = 0; i < length && i < VALUE_LIMIT; i++)
      add_escaped(&text, value[i], '"');
   add(&text, "\"", 1);
   if (length > VALUE_LIMIT)
      add(&text, "...", 3);
   send(frame, line, name, &text);
}

// Only an array is shown, because a pointer doesn't say how many values it points to.
void __worlds_ints(int frame, int line, const char *name, const int *value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   if ((const void *)value != at)
      return;
   struct text text = {.length = 0};
   size_t count = size / sizeof *value;
   add(&text, "{", 1);
   for (size_t i = 0; i < count && i < ARRAY_LIMIT; i++)
      add_format(&text, i ? ", %d" : "%d", value[i]);
   add(&text, count > ARRAY_LIMIT ? ", ...}" : "}", count > ARRAY_LIMIT ? 6 : 1);
   send(frame, line, name, &text);
}

void __worlds_doubles(int frame, int line, const char *name, const double *value, unsigned long size, const void *at)
{
   if (stopped)
      return;
   if ((const void *)value != at)
      return;
   struct text text = {.length = 0};
   size_t count = size / sizeof *value;
   add(&text, "{", 1);
   for (size_t i = 0; i < count && i < ARRAY_LIMIT; i++) {
      if (i)
         add(&text, ", ", 2);
      add_double(&text, value[i]);
   }
   add(&text, count > ARRAY_LIMIT ? ", ...}" : "}", count > ARRAY_LIMIT ? 6 : 1);
   send(frame, line, name, &text);
}

void __worlds_other(int frame, int line, const char *name, ...)
{
   (void)frame, (void)line, (void)name;
}
