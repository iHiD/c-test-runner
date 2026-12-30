FROM alpine:3.24.4@sha256:f59abe656b692d901e184be3445e084786602108599d2a51d229c0f5a48c71bf
RUN apk add --no-cache coreutils gcc libc-dev make python3
# bin/trace_lines.py parses main.c with tree-sitter. Where pip has no wheel for the platform, it builds one with python3-dev.
RUN apk add --no-cache --virtual .tree-sitter-build python3-dev py3-pip \
    && pip install --no-cache-dir --break-system-packages --root-user-action=ignore tree-sitter==0.27.0 tree-sitter-c==0.24.2 \
    && apk del .tree-sitter-build
WORKDIR /opt/test-runner
# Compile the track's Unity once, so runs can link it instead of compiling unity.c each time.
ARG UNITY_URL=https://raw.githubusercontent.com/exercism/c/fd2897b353504d778f308a88ab0244f8ede8e582/exercises/practice/hello-world/test-framework
ADD ${UNITY_URL}/unity.c ${UNITY_URL}/unity.h ${UNITY_URL}/unity_internals.h test-framework/
RUN gcc -std=c99 -g -Wall -Wextra -pedantic -Werror -Wmissing-declarations -DUNITY_SUPPORT_64 -DUNITY_OUTPUT_COLOR -c test-framework/unity.c -o unity.o
COPY . .
RUN gcc -g -O1 -c program-support/crash_report.c -o program-support/crash_report.o
RUN gcc -std=c99 -O1 -Wall -Wextra -c program-support/worlds_trace.c -o program-support/worlds_trace.o
RUN gcc -std=c99 -O1 -Wall -Wextra -c program-support/worlds_stdout.c -o program-support/worlds_stdout.o
# Compile the Worlds engine's interop.c once, so builds of a program with the same interop.c and interop.h can link it.
ARG INTEROP_URL=https://raw.githubusercontent.com/exercism/worlds/b794f6210410c2ffc076393ea0e02d76b8d94980/languages/c/files
ADD ${INTEROP_URL}/interop.c ${INTEROP_URL}/interop.h program-support/interop/
RUN gcc -std=c99 -g -c program-support/interop/interop.c -o program-support/interop/interop.o
ENTRYPOINT ["/opt/test-runner/bin/run.sh"]
