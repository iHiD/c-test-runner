// Linked into every program that bin/build-program.sh builds.
// When the program crashes, this writes the signal, the assertion that failed (if any)
// and the addresses on the stack to the file named by PROGRAM_CRASH_REPORT,
// so bin/run-program.sh can say where it crashed.
// The program then dies of the same signal, so its exit code and error output are unchanged.

#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <unwind.h>

#define MAX_FRAMES 100

static const int crash_signals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
static const char *report_path;
static int report_fd = -1;
static int frames;
static uintptr_t asserted_from[MAX_FRAMES];
static int asserted_frames;
static const char *failed_assertion;
static char alternate_stack[64 * 1024];

static void write_number(uintptr_t value)
{
   char digits[2 + 2 * sizeof value + 1];
   int length = 0;
   digits[length++] = '0';
   digits[length++] = 'x';
   for (int shift = (int)(8 * sizeof value) - 4; shift >= 0; shift -= 4)
      digits[length++] = "0123456789abcdef"[(value >> shift) & 15];
   digits[length++] = '\n';
   if (write(report_fd, digits, length) < 0)
      return;
}

static uintptr_t frame_address(struct _Unwind_Context *context)
{
   int before = 0;
   uintptr_t address = _Unwind_GetIPInfo(context, &before);
   // A return address points after the call, so step back into the call itself.
   return !before && address > 0 ? address - 1 : address;
}

static _Unwind_Reason_Code write_frame(struct _Unwind_Context *context, void *unused)
{
   (void)unused;
   write_number(frame_address(context));
   return ++frames < MAX_FRAMES ? _URC_NO_REASON : _URC_END_OF_STACK;
}

static _Unwind_Reason_Code keep_frame(struct _Unwind_Context *context, void *unused)
{
   (void)unused;
   asserted_from[asserted_frames] = frame_address(context);
   return ++asserted_frames < MAX_FRAMES ? _URC_NO_REASON : _URC_END_OF_STACK;
}

static void report_crash(int signal_number)
{
   report_fd = open(report_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
   if (report_fd >= 0) {
      write_number((uintptr_t)signal_number);
      // The C library's abort has no unwind information, so the stack of a failed assertion
      // is the one kept when the assertion failed.
      if (failed_assertion) {
         if (write(report_fd, "assertion ", 10) < 0 || write(report_fd, failed_assertion, strlen(failed_assertion)) < 0 ||
             write(report_fd, "\n", 1) < 0)
            failed_assertion = NULL;
         for (int i = 0; i < asserted_frames; i++)
            write_number(asserted_from[i]);
      } else {
         _Unwind_Backtrace(write_frame, NULL);
      }
      close(report_fd);
   }
   signal(signal_number, SIG_DFL);
   raise(signal_number);
}

// bin/build-program.sh links with --wrap=__assert_fail, so assert calls this first.
void __real___assert_fail(const char *assertion, const char *file, int line, const char *function);

void __wrap___assert_fail(const char *assertion, const char *file, int line, const char *function)
{
   if (report_path) {
      failed_assertion = assertion;
      _Unwind_Backtrace(keep_frame, NULL);
   }
   __real___assert_fail(assertion, file, line, function);
}

__attribute__((constructor)) static void start_crash_report(void)
{
   report_path = getenv("PROGRAM_CRASH_REPORT");
   if (!report_path)
      return;

   // A stack of its own lets the handler run when the program has run out of stack.
   stack_t stack = {.ss_sp = alternate_stack, .ss_size = sizeof alternate_stack};
   sigaltstack(&stack, NULL);

   struct sigaction action;
   memset(&action, 0, sizeof action);
   action.sa_handler = report_crash;
   action.sa_flags = SA_ONSTACK | SA_RESETHAND;
   sigemptyset(&action.sa_mask);
   for (size_t i = 0; i < sizeof crash_signals / sizeof crash_signals[0]; i++)
      sigaction(crash_signals[i], &action, NULL);
}
