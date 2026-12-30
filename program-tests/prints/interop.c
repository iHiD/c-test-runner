#define _POSIX_C_SOURCE 200809L

#include "interop.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static FILE *calls;
static FILE *replies;
static char *reply;
static size_t reply_size;

// A student's atexit handler can't keep the program alive after _exit.
static void stop(int code)
{
   fflush(NULL);
   _exit(code);
}

const char *exec_interop(const char *name, int line, const char *format, ...)
{
   va_list args;

   fprintf(calls, "%s\t%d", name, line);
   va_start(args, format);
   vfprintf(calls, format, args);
   va_end(args);
   fputc('\n', calls);
   fflush(calls);

   if (getline(&reply, &reply_size, replies) < 0)
      stop(1);
   reply[strcspn(reply, "\n")] = '\0';

   char *value = strchr(reply, '\t');
   if (value)
      *value++ = '\0';
   if (strcmp(reply, "done") == 0)
      stop(0);
   if (strcmp(reply, "ok") != 0)
      stop(1);
   return value ? value : "";
}

__attribute__((constructor)) static void start_interop(void)
{
   const char *calls_path = getenv("INTEROP_CALLS");
   const char *replies_path = getenv("INTEROP_REPLIES");

   if (!calls_path || !replies_path || !(calls = fopen(calls_path, "w")) ||
       !(replies = fopen(replies_path, "r"))) {
      fputs("INTEROP_CALLS and INTEROP_REPLIES must name the two pipes.\n", stderr);
      _exit(1);
   }
   exec_interop("program_started", 0, "");
}
