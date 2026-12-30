#!/usr/bin/env sh

# Synopsis:
# Build the program in a folder once, so bin/run-program.sh can run it any number of times.

# Arguments:
# $1: path to the folder that holds the program, with main.c as its entry file

# Output:
# The compiler's output, error output and exit code.
# The built program is left in the folder as `program`,
# and the features it adds to the runner's are listed in `program.features`.
# If the program doesn't compile, the script also sends an error_raised event to the caller for each error.

# Example:
# ./bin/build-program.sh path/to/program/folder/

if [ -z "$1" ]; then
    echo "usage: ./bin/build-program.sh path/to/program/folder/" >&2
    exit 1
fi

if [ -n "${INTEROP_CALLS:-}" ]; then
    printf '@launched\ttests.results_per_test\tprograms.stdout\tprograms.structured_errors\n' > "${INTEROP_CALLS}"
fi

runner_dir=$(cd "$(dirname "$0")/.." && pwd)
support_dir="${runner_dir}/program-support"

cd "$1" || exit 1

: > program.features
mkdir -p .worlds

# Every program has the same interop.c from the Worlds engine, so the image has it compiled.
# Each other file is compiled into .worlds/, so the copy of main.c below can be linked with the same objects.
sources=""
objects=""
for file in *.c; do
    if [ "${file}" = interop.c ] && cmp -s interop.c "${support_dir}/interop/interop.c" && cmp -s interop.h "${support_dir}/interop/interop.h"; then
        objects="${objects} ${support_dir}/interop/interop.o"
    else
        sources="${sources} ${file}"
        [ "${file}" = main.c ] || objects="${objects} .worlds/${file%.c}.o"
    fi
done

# gcc writes a SARIF file for each source file, which lists the errors as data.
# The program is built without PIE, so bin/run-program.sh can look up the addresses in a crash report,
# and with assert's failure going through program-support/crash_report.c, which keeps the stack.
# The student's own code is compiled first, so the compiler's errors and warnings describe it.
# It compiles in the background while the copy of main.c below is written and compiled.
find . -maxdepth 1 -name '*.sarif' -delete
compiler_output=.worlds/compiler-output
(
    status=0
    for file in ${sources}; do
        gcc -std=c99 -Wall -Wextra -pedantic -g -fdiagnostics-add-output=sarif -c "${file}" -o ".worlds/${file%.c}.o" || status=$?
    done
    exit "${status}"
) 2> "${compiler_output}" &
student_build=$!

# Then the program is built from a copy of main.c that sends each line as it starts,
# the variables each line set, and each print with its line.
# Every line stays where it was, so __LINE__ is the line in the student's main.c.
# The headers come before main.c's own lines,
# so the copy is given the feature macros (such as _POSIX_C_SOURCE) that main.c defines.
traced=false
if [ -f main.c ]; then
    feature_macros=$(sed -n 's/^[[:space:]]*#[[:space:]]*define[[:space:]][[:space:]]*\(_[A-Z_]*_SOURCE\)[[:space:]]*\([0-9A-Za-z_]*\).*$/-D\1=\2/p' main.c)
    # shellcheck disable=SC2086
    {
        printf '#include "%s/worlds_stdout.h"\n' "${support_dir}"
        printf '#include "%s/worlds_trace.h"\n' "${support_dir}"
        printf '#line 1 "main.c"\n'
        python3 -I "${runner_dir}/bin/trace_lines.py" main.c
    } > .worlds/main.c &&
        gcc -std=c99 -w -iquote . ${feature_macros} -g -c .worlds/main.c -o .worlds/traced.o > /dev/null 2>&1 &&
        traced=true
fi

wait "${student_build}"
exit_code=$?
cat "${compiler_output}" >&2
if [ "${exit_code}" -ne 0 ]; then
    python3 "${runner_dir}/bin/program_errors.py" compile . "${compiler_output}"
fi
find . -maxdepth 1 -name '*.sarif' -delete
if [ "${exit_code}" -ne 0 ]; then
    exit "${exit_code}"
fi

# If the copy doesn't build, the program is built from the student's code, with no lines and with prints sent to stdout.
# shellcheck disable=SC2086
if ${traced} && gcc -no-pie -Wl,--wrap=__assert_fail -o program .worlds/traced.o ${objects} \
    "${support_dir}/crash_report.o" "${support_dir}/worlds_trace.o" "${support_dir}/worlds_stdout.o" > /dev/null 2>&1; then
    printf 'programs.executed_lines\nprograms.stdout_per_line\n' >> program.features
    exit 0
fi
[ -f main.c ] && objects=".worlds/main.o ${objects}"
# shellcheck disable=SC2086
gcc -no-pie -Wl,--wrap=__assert_fail -o program ${objects} "${support_dir}/crash_report.o" 2> "${compiler_output}"
exit_code=$?
cat "${compiler_output}" >&2
if [ "${exit_code}" -ne 0 ]; then
    python3 "${runner_dir}/bin/program_errors.py" compile . "${compiler_output}"
fi
exit "${exit_code}"
