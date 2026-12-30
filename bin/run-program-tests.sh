#!/usr/bin/env sh

# Synopsis:
# Test bin/build-program.sh and bin/run-program.sh by building the programs in
# program-tests/ and running them with a stand-in for the caller on the other
# end of the two named pipes.

# Output:
# Outputs what differs from the expected calls, output and exit codes.

# Example:
# ./bin/run-program-tests.sh

exit_code=0
work_dir=$(mktemp -d)

# Copies a program's folder to a place the build can write to, and builds it.
# Every event the build sends is recorded in build-events.
# $1: program folder
build_program() {
    if [ -d "${work_dir}/program" ]; then rm -r "${work_dir}/program"; fi
    cp -r "$1" "${work_dir}/program"
    if [ -p "${work_dir}/build-calls" ]; then rm "${work_dir}/build-calls"; fi
    mkfifo "${work_dir}/build-calls"
    cat "${work_dir}/build-calls" > "${work_dir}/build-events" &
    reader=$!
    # The build opens the pipe more than once, so this end stays open until it has finished, as the caller's does.
    exec 7> "${work_dir}/build-calls"
    INTEROP_CALLS="${work_dir}/build-calls" bin/build-program.sh "${work_dir}/program" > "${work_dir}/build-output" 2>&1
    build_exit_code=$?
    exec 7>&-
    wait "${reader}"
}

# Runs the built program, records each line it sends, and answers each one with the given reply.
# $1: reply to each call
run_program() {
    rm -f "${work_dir}/calls" "${work_dir}/replies"
    mkfifo "${work_dir}/calls" "${work_dir}/replies"
    : > "${work_dir}/received"

    INTEROP_CALLS="${work_dir}/calls" INTEROP_REPLIES="${work_dir}/replies" \
        bin/run-program.sh "${work_dir}/program" > "${work_dir}/output" 2>&1 &
    program=$!

    # A program that never opens the pipes would leave these opens waiting, so they run in the background.
    (
        exec 3< "${work_dir}/calls" 4> "${work_dir}/replies"
        while IFS= read -r call <&3; do
            echo "${call}" >> "${work_dir}/received"
            case "${call}" in @*) continue ;; esac
            case "${call}" in
                program_started*) printf 'ok\n' >&4 ;;
                *) printf '%b\n' "$1" >&4 ;;
            esac
        done
    ) &
    caller=$!

    wait "${program}"
    program_exit_code=$?
    # The caller may still be reading what the program sent. Opening a pipe to read and write doesn't wait,
    # and lets the caller's own opens finish if the program never opened the pipes.
    # The caller then reads to the end of the calls, and is stopped if it takes too long.
    exec 5<> "${work_dir}/calls" 6<> "${work_dir}/replies"
    exec 5>&- 6>&-
    (sleep 10; kill "${caller}" 2> /dev/null) &
    timer=$!
    wait "${caller}" 2> /dev/null
    kill "${timer}" 2> /dev/null
}

check() {
    if [ "$2" != "$3" ]; then
        echo "$1: expected '$3', got '$2'"
        exit_code=1
    fi
}

echo "maze: one build, then three runs of it"
build_program program-tests/maze
check "maze: build exit code" "${build_exit_code}" 0
# The runs below would fail if they built the program again.
rm "${work_dir}/program/main.c"

echo "maze: comparing the calls to expected_calls.txt"
run_program 'ok\ttrue'
diff "${work_dir}/received" program-tests/maze/expected_calls.txt || exit_code=1
check "maze: exit code" "${program_exit_code}" 0
check "maze: output" "$(cat "${work_dir}/output")" ""

echo "maze: a failed call stops the program"
run_program 'error\tYou walked into a wall'
check "maze, failed call: calls" "$(tr '\n\t' ', ' < "${work_dir}/received")" "@launched tests.results_per_test programs.stdout programs.structured_errors programs.executed_lines programs.stdout_per_line,program_started 0,@line_started 7,move 7,"
check "maze, failed call: exit code" "${program_exit_code}" 1

echo "maze: a done reply ends the program"
run_program 'done'
check "maze, done: calls" "$(tr '\n\t' ', ' < "${work_dir}/received")" "@launched tests.results_per_test programs.stdout programs.structured_errors programs.executed_lines programs.stdout_per_line,program_started 0,@line_started 7,move 7,"
check "maze, done: exit code" "${program_exit_code}" 0

echo "prints: each print to stdout is sent with its line, and other output is left alone"
build_program program-tests/prints
check "prints: build exit code" "${build_exit_code}" 0
run_program 'ok'
diff "${work_dir}/received" program-tests/prints/expected_calls.txt || exit_code=1
check "prints: exit code" "${program_exit_code}" 0
check "prints: output" "$(cat "${work_dir}/output")" "$(printf 'to stderr\nplain')"

echo "lines: each line is sent as it starts, then the variables it set"
build_program program-tests/lines
check "lines: build exit code" "${build_exit_code}" 0
run_program 'ok\tfalse'
diff "${work_dir}/received" program-tests/lines/expected_calls.txt || exit_code=1
check "lines: exit code" "${program_exit_code}" 0
check "lines: output" "$(cat "${work_dir}/output")" ""

echo "long-loop: lines stop being sent after 10,000"
build_program program-tests/long-loop
check "long-loop: build exit code" "${build_exit_code}" 0
run_program 'ok'
check "long-loop: line events" "$(grep -c '^@line_started' "${work_dir}/received")" 10000
check "long-loop: stop event" "$(grep '^@lines_stopped' "${work_dir}/received" | tr '\t' ' ')" "@lines_stopped 9"
check "long-loop: print" "$(grep '^@stdout_written' "${work_dir}/received" | tr '\t' ' ')" "@stdout_written 10 499999500000\\n"

echo "own-interop: a program with its own interop.c compiles it"
cp -r program-tests/maze "${work_dir}/own-interop"
printf '// A change to the engine'"'"'s file.\n' >> "${work_dir}/own-interop/interop.c"
build_program "${work_dir}/own-interop"
check "own-interop: build exit code" "${build_exit_code}" 0
check "own-interop: interop object" "$(ls "${work_dir}/program/.worlds/interop.o" 2> /dev/null)" "${work_dir}/program/.worlds/interop.o"
run_program 'ok\ttrue'
diff "${work_dir}/received" program-tests/maze/expected_calls.txt || exit_code=1

echo "warnings: the build shows the warnings for the student's code, and still sends lines"
build_program program-tests/warnings
check "warnings: build exit code" "${build_exit_code}" 0
check "warnings: features" "$(tr '\n' ' ' < "${work_dir}/program/program.features")" "programs.executed_lines programs.stdout_per_line "
grep -q "main.c:3:[0-9]*: warning: unused variable 'unused'" "${work_dir}/build-output" || {
    echo "warnings: the build's output has no warning for line 3"
    cat "${work_dir}/build-output"
    exit_code=1
}

echo "undefined-function: the linker's error and exit code come back from the build"
build_program program-tests/undefined-function
check "undefined-function: build exit code" "${build_exit_code}" 1
grep -q "undefined reference to .jump'" "${work_dir}/build-output" || {
    echo "undefined-function: the build's output has no error for jump"
    cat "${work_dir}/build-output"
    exit_code=1
}

echo "does-not-compile: the compiler's error and exit code come back from the build"
build_program program-tests/does-not-compile
check "does-not-compile: build exit code" "${build_exit_code}" 1
grep -q "main.c:3:[0-9]*: error" "${work_dir}/build-output" || {
    echo "does-not-compile: the build's output has no compile error for line 3"
    cat "${work_dir}/build-output"
    exit_code=1
}

echo "does-not-compile: a program that wasn't built doesn't run"
run_program 'ok'
check "does-not-compile: exit code" "${program_exit_code}" 1
grep -q "Run bin/build-program.sh first" "${work_dir}/output" || {
    echo "does-not-compile: the output doesn't say that the program wasn't built"
    exit_code=1
}

echo "two-compile-errors: the build sends one event for each error"
build_program program-tests/two-compile-errors
check "two-compile-errors: build exit code" "${build_exit_code}" 1
diff "${work_dir}/build-events" program-tests/two-compile-errors/expected_events.txt || exit_code=1

echo "crash: the run sends the signal and the places in main.c that were running"
build_program program-tests/crash
check "crash: build exit code" "${build_exit_code}" 0
run_program 'ok'
check "crash: exit code" "${program_exit_code}" 139
diff "${work_dir}/received" program-tests/crash/expected_calls.txt || exit_code=1

rm -r "${work_dir}"
exit ${exit_code}
