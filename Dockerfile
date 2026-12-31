# syntax=docker/dockerfile:1
# check=skip=FromPlatformFlagConstDisallowed
# win4wine in Docker, for trying it and for building it on another machine.
#
# A desktop in the browser (the last stage; docker/desktop.sh):
#
#   docker build --platform linux/amd64 -t win4wine .
#   docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user win4wine
#
# and open http://localhost:6080/. That is the ReactOS shell, which needs no
# media. For the others, mount your own ISO; it never becomes part of the image:
#
#   docker run ... -v /path/to/WindowsXPSP3.iso:/media.iso:ro win4wine xp
#
# Only the builds, as .local/ of a checkout has them (wine-install, bridge,
# bin/w4w), written to DIR:
#
#   docker build --target dist --output DIR .
#   docker build --target dist --output DIR --platform linux/arm64 .
#
# The second is for an ARM64 machine: w4w and the bridge for ARM64, and the
# x86-64 Wine, which runs there under Box64 (scripts/box64-wine.sh).
#
# It needs BuildKit (Docker 23 or later has it on). Wine takes long to build
# the first time; its source and objects stay in BuildKit's cache, so a changed
# patch compiles only what it touches. --build-arg JOBS=N limits its parallel jobs.

# The packages of .github/workflows/wine.yml, so that this Wine is configured
# as a release's is
FROM debian:trixie AS toolchain
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential flex bison pkg-config git ca-certificates gettext \
        gcc-mingw-w64-i686 gcc-mingw-w64-x86-64 golang-go \
        libxcb1-dev libxcb-composite0-dev libxcb-damage0-dev libxcb-shape0-dev libxcb-xtest0-dev \
        libxcb-randr0-dev libxcb-present-dev libxcb-render0-dev libxcb-xfixes0-dev \
        libx11-dev libxcursor-dev \
        libglib2.0-dev libgdk-pixbuf-2.0-dev libcairo2-dev libpango1.0-dev libwayland-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src

# w4w and .local/bridge, for the machine that they will run on. With .git:
# bridge-wm/build.sh records the commit's sources, which scripts/setup.sh checks.
FROM toolchain AS bridge
COPY . .
RUN git config --global --add safe.directory /src && w4w/build.sh && bridge-wm/build.sh

# Wine is x86-64 whatever the target is (wine/build.sh)
FROM --platform=linux/amd64 debian:trixie AS wine
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential flex bison pkg-config git ca-certificates gettext \
        gcc-mingw-w64-i686 gcc-mingw-w64-x86-64 golang-go \
        libx11-dev libxext-dev libxrender-dev libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev \
        libxcomposite-dev libfreetype-dev libfontconfig-dev libgnutls28-dev libgl-dev libasound2-dev \
        libpulse-dev libdbus-1-dev libudev-dev libcups2-dev \
        libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
# Only what the build reads, so that other changes do not build Wine again
COPY w4w w4w
COPY wine wine
ARG JOBS=
RUN --mount=type=cache,target=/src/.local/wine-upstream,sharing=locked \
    --mount=type=cache,target=/src/.local/wine-build-release,sharing=locked \
    JOBS=${JOBS:-$(nproc)} WIN4WINE_RELEASE=1 wine/build.sh

FROM scratch AS dist
COPY --from=wine /src/.local/wine-install /wine-install
COPY --from=bridge /src/.local/bridge /bridge
COPY --from=bridge /src/.local/bin/w4w /bin/w4w

FROM debian:trixie AS desktop
ARG TARGETARCH
RUN [ "$TARGETARCH" = amd64 ] || { echo 'The desktop is for x86-64: build it with --platform linux/amd64' >&2; exit 1; }
# scripts/setup.sh's packages for a session, without those for hardware, the
# login screen, printers and file sharing; and an X server that VNC shows
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        libx11-6 libxext6 libxrender1 libxrandr2 libxi6 libxcursor1 libxinerama1 libxcomposite1 libxfixes3 \
        libfreetype6 libfontconfig1 libgnutls30t64 libgl1 libgl1-mesa-dri libegl1 libasound2t64 libpulse0 \
        libdbus-1-3 libudev1 libcups2t64 libunwind8 \
        libgstreamer1.0-0 libgstreamer-plugins-base1.0-0 \
        gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
        gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav \
        cabextract p7zip-full xvfb xauth x11-xserver-utils x11-xkb-utils xinput xterm \
        libxcb1 libxcb-composite0 libxcb-damage0 libxcb-shape0 libxcb-xtest0 libxcb-randr0 \
        libxcb-present0 libxcb-render0 libxcb-xfixes0 libwayland-client0 libxkbcommon0 \
        libglib2.0-0t64 libgdk-pixbuf-2.0-0 libcairo2 libpango-1.0-0 libpangocairo-1.0-0 librsvg2-common \
        ca-certificates curl dbus dbus-x11 locales fonts-noto-cjk fcitx5 fcitx5-mozc \
        tigervnc-standalone-server tigervnc-tools novnc websockify tini \
    && rm -rf /var/lib/apt/lists/* \
    && sed -i 's/^# *\(\(en_US\|ja_JP\|de_DE\)\.UTF-8 UTF-8\)/\1/' /etc/locale.gen && locale-gen \
    && useradd --uid 1000 --create-home user \
    && install -d -m 1777 /tmp/.X11-unix \
    && ln -s vnc.html /usr/share/novnc/index.html
WORKDIR /opt/win4wine
# What w4w and the session read from a checkout
COPY prefix prefix
COPY resources resources
COPY scripts scripts
COPY session/app-defaults session/app-defaults
COPY wine/patches wine/patches
COPY xp-explorer xp-explorer
COPY --from=dist / .local/
COPY docker/desktop.sh docker/desktop.sh
USER user
# The prefixes, the extracted files, the settings and the user's own files
VOLUME /home/user
EXPOSE 5900 6080
ENTRYPOINT ["tini", "--", "/opt/win4wine/docker/desktop.sh"]
CMD ["reactos"]
