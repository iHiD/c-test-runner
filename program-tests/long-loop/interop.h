#ifndef INTEROP_H
#define INTEROP_H

// Sends a call and returns the reply's value, which lasts until the next call.
// The format describes the arguments as printf does, with a tab before each one.
const char *exec_interop(const char *name, int line, const char *format, ...);

#endif
