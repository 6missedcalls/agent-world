# Development checks only. The release workflow owns the installers and signing.
FROM ubuntu:24.04@sha256:2cdbdced2e493da98397988c0b9d4da21e8d4e4294a9bda51ee17d2df95e246a AS build
SHELL ["/bin/bash", "-euo", "pipefail", "-c"]
RUN apt-get -o Acquire::Retries=2 update -qq && \
    DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=2 install -yq --no-install-recommends \
    ca-certificates g++ cmake make pkg-config ninja-build python3 git curl libboost-json-dev libsqlite3-dev \
    libuv1-dev libsdl2-dev libcurl4-openssl-dev libssl-dev libgl1-mesa-dev xorg-dev fonts-dejavu-core \
    fonts-dejavu-extra xdg-utils xvfb xauth xdotool libgl1-mesa-dri libglx-mesa0 nodejs ccache

WORKDIR /app
COPY source.tar /tmp/source.tar
RUN test "$(uname -m)" = x86_64 && mkdir /report && \
    git get-tar-commit-id < /tmp/source.tar | tee /report/commit && tar xf /tmp/source.tar
ENV AGENT_WORLD_ASSET_URL=https://github.com/6missedcalls/agent-world/releases/download/assets-v1/agent-world-assets-v1.zip
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON \
    -DBUILD_TESTING=ON -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
RUN --mount=type=cache,id=agent-world-linux-x64,target=/cache \
    CCACHE_DIR=/cache cmake --build build --parallel 8

FROM build AS verify
ENV LIBGL_ALWAYS_SOFTWARE=1
RUN timeout 60 cmake --install build --config Release --component game --prefix /app/stage && \
    timeout 60 python3 -IB tests/test_install.py stage build/desktop-assets && \
    timeout --kill-after=5 90 xvfb-run -a -s "-screen 0 1440x900x24" python3 -B tests/smoke_linux_window.py stage/bin/agent-world-window

# Keep the staged install on disk. Give disposable test databases a local
# scratch filesystem so remote layer flushes do not consume the hook deadline.
# The integration test still runs eight concurrent writers with the same budget.
RUN --mount=type=tmpfs,target=/tmp ctest --test-dir build -C Release --output-on-failure --no-tests=error --output-junit /report/tests.xml && \
    python3 -IB script/verify_before_release.py --check-report /report/tests.xml

FROM scratch AS report
COPY --from=verify /report/commit /report/tests.xml /
