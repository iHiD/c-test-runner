#!/usr/bin/env sh

# Synopsis:
# Build the program in a folder once, so bin/run-program.sh can run it any number of times.

# Arguments:
# $1: path to the folder that holds the program, with main.c as its entry file

# Output:
# The compiler's output, error output and exit code.
# The built program is left in the folder as `program`,
# and the features it adds to the runner's are listed in `program.features`.

# Example:
# ./bin/build-program.sh path/to/program/folder/

if [ -z "$1" ]; then
    echo "usage: ./bin/build-program.sh path/to/program/folder/" >&2
    exit 1
fi

if [ -n "${INTEROP_CALLS:-}" ]; then
    printf '@launched\ttests.results_per_test\tprograms.stdout\n' > "${INTEROP_CALLS}"
fi

runner_dir=$(cd "$(dirname "$0")/.." && pwd)
support_dir="${runner_dir}/program-support"

cd "$1" || exit 1

: > program.features

# The student's own code is built first, so the compiler's errors and warnings describe it.
gcc -std=c99 -Wall -Wextra -pedantic -o program *.c || exit

if [ ! -f main.c ]; then
    exit 0
fi

# Then the program is built again from a copy of main.c that sends each line as it starts,
# and the variables each line set. Every line stays where it was, so __LINE__ is the line in the student's main.c.
mkdir -p .worlds
{
    printf '#include "%s/worlds_trace.h"\n' "${support_dir}"
    printf '#line 1 "main.c"\n'
    python3 "${runner_dir}/bin/trace_lines.py" main.c
} > .worlds/main.c || exit 0

# The header comes before main.c's own lines,
# so the copy is given the feature macros (such as _POSIX_C_SOURCE) that main.c defines.
feature_macros=$(sed -n 's/^[[:space:]]*#[[:space:]]*define[[:space:]][[:space:]]*\(_[A-Z_]*_SOURCE\)[[:space:]]*\([0-9A-Za-z_]*\).*$/-D\1=\2/p' main.c)
other_files=$(ls *.c | grep -vx main.c)

# If the copy doesn't build, the program built from the student's code is kept, and no lines are sent.
# shellcheck disable=SC2086
if gcc -std=c99 -w -iquote . ${feature_macros} -o .worlds/program .worlds/main.c ${other_files} \
    "${support_dir}/worlds_trace.o" > /dev/null 2>&1; then
    mv .worlds/program program
    printf 'programs.executed_lines\n' >> program.features
fi
