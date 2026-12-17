# RenderSeat Client

<img src="app/res/moonlight.svg" alt="RenderSeat app icon" width="96">

RenderSeat Client streams a remote workstation for game development. It is based on
[Moonlight PC](https://moonlight-stream.org) and pairs with
[RenderSeat Host](https://github.com/jaelliot/Sunshine) or other compatible GameStream hosts.
The reference development setup uses an Apple Silicon Mac and the X11 desktop on Compute2.

Upstream Moonlight has mobile versions for [Android](https://github.com/moonlight-stream/moonlight-android) and [iOS](https://github.com/moonlight-stream/moonlight-ios), plus a [Discord community](https://moonlight-stream.org/discord) and [translation project](https://hosted.weblate.org/projects/moonlight/moonlight-qt/).

 [![Upstream Moonlight build](https://img.shields.io/github/actions/workflow/status/moonlight-stream/moonlight-qt/build.yml?branch=master)](https://github.com/moonlight-stream/moonlight-qt/actions/workflows/build.yml?query=branch%3Amaster)
 [![Upstream Moonlight downloads](https://img.shields.io/github/downloads/moonlight-stream/moonlight-qt/total)](https://github.com/moonlight-stream/moonlight-qt/releases)
 [![Translation Status](https://hosted.weblate.org/widgets/moonlight/-/moonlight-qt/svg-badge.svg)](https://hosted.weblate.org/projects/moonlight/moonlight-qt/)

## Features
 - Hardware accelerated video decoding on Windows, Mac, and Linux
 - H.264, HEVC, and AV1 codec support (AV1 requires Sunshine and a supported host GPU)
 - YUV 4:4:4 support (Sunshine only)
 - HDR streaming support
 - 7.1 surround sound audio support
 - 10-point multitouch support (Sunshine only)
 - Gamepad support with force feedback and motion controls for up to 16 players
 - Support for both pointer capture (for games) and direct mouse control (for remote desktop)
 - Support for passing system-wide keyboard shortcuts like Alt+Tab to the host
 - Ctrl+Alt+Shift+P opens Settings from a desktop stream and leaves the host app running

On macOS, **Command+Shift+W** or the streaming window’s close button disconnects
and leaves the host application running.

Open a computer tile’s menu to see its connected address and enable
**Prefer saved address** for an address added manually. RenderSeat checks
that address first and can fall back to the other known addresses. For
a host reachable over Tailscale, add its Tailscale address and enable this preference before
verifying a Tailscale Desktop stream.

### Session identity for Rider, VS Code, and agents

Use the executable in the installed Mac bundle as the local session interface.
It works from an IDE or terminal running as the same macOS user as RenderSeat.

```sh
client=/Applications/RenderSeat.app/Contents/MacOS/Moonlight
"$client" session build-json
"$client" session status-json
"$client" session watch
```

`status-json` returns a schema 1 snapshot. `watch` prints the first snapshot and
each observed change as newline-delimited JSON. The states are `streaming`,
`idle`, and `unavailable`. Clear any selected session on idle, unavailable,
an unknown schema, or watcher exit. Use a fresh snapshot before an action.

| Field | Meaning |
| --- | --- |
| `host_id`, `host_name` | Saved paired host UUID and display name |
| `host_address` | Host address used to launch the current stream |
| `app_id`, `app_name` | Streamed app on that host, such as Desktop |
| `stream_id` | Opaque UUID assigned when this connection succeeds. Reconnecting creates a new UUID. |
| `renderer_epoch` | Generation of the client renderer within this stream. Recreation invalidates shared frames. |
| `build_revision` | Revision compiled into the running client |
| `can_share_view`, `shared_frame` | Mac frame-sharing availability and the current shared frame ID when present |

Use `stream "Workstation" "Desktop"` to launch through the existing client.
Wait for the matching host and app in `watch`. If the stream is already
active, pass its current UUID to `session focus UUID` or
`session disconnect UUID`. A command for a superseded UUID returns
`error stale-stream` while another stream is active. The original plain-text
`session status` and numeric IDs remain available to existing scripts.

### Share the current view with an agent

With the Mac stream focused, press **Control+Option+Shift+Y** once. The SDR
Metal renderer publishes the next presented composition with the visible video
bounds and a timestamp. An IDE or agent uses `session view UUID` to read the
local PNG path after `shared_frame` appears in the snapshot. Check
`stream_id`, `renderer_epoch`, and `frame_id` again immediately after loading
the PNG. The stream displays a confirmation when the frame is ready.
Press **Control+Option+Shift+U** to clear the published frame or cancel a
share in progress. A new share, renderer recreation, or disconnect also
expires the previous frame. A fresh share is appropriate before giving screen-dependent
instructions. Use Unreal queries for the current level, selection, and play
state.

On Mac Metal streams, the performance overlay shows cumulative frames
submitted to Metal, superseded before drawing, and presented to the
display. Renderer submission time measures the time in the submission call.

Apache Guacamole gives a live tunnel its own UUID and reports tunnel state
changes. RustDesk tracks the peer, connection, and window identities, and
checks the current window when routing input. These are direct precedents for
tracking a saved workstation and the current RenderSeat connection.
[Guacamole tunnel API](https://guacamole.apache.org/doc/guacamole-common-js/Guacamole.HTTPTunnel.html) ·
[RustDesk connection manager](https://github.com/rustdesk/rustdesk/blob/master/src/ui/cm.tis) ·
[RustDesk window input routing](https://github.com/rustdesk/rustdesk/blob/master/src/flutter_ffi.rs)

The desktop ScreenCast portal scopes capture to a session and documents which
stream identifiers can be recycled. LiveKit treats a full reconnect as a
fresh join. RenderSeat uses a new stream UUID after reconnect and invalidates
the frame when the renderer changes.
[Desktop ScreenCast portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.ScreenCast.html) ·
[LiveKit connection lifecycle](https://docs.livekit.io/intro/basics/connect/)

### macOS clipboard paste

Copy text in a Mac app, focus the stream window, and press **Command+V**. The
clipboard prototype supports up to 16 KiB of plain UTF-8 text from the Mac to a
compatible Linux X11 host with `native_clipboard_paste` enabled. It sends the
text when you press Paste. With X11 clipboard ownership tracking enabled,
copying on Ubuntu after the Mac clipboard was detected makes Ubuntu’s selection
take precedence. A paste with no new Mac content uses the current Ubuntu
clipboard. A host without native clipboard support receives the regular key
shortcut.

## Downloads
- [RenderSeat Client releases](https://github.com/jaelliot/moonlight-qt/releases)

For private Mac updates, open the staged package in macOS Installer when
RenderSeat is closed. Installer replaces `/Applications/RenderSeat.app` and
keeps the saved hosts. If macOS asks for Local Network access after a signing
change, allow access to connect to Compute2 over the LAN. You can turn off
automatic discovery in Settings if you use a saved host.

### Upstream Moonlight packages
- [Windows, macOS, and Steam Link](https://github.com/moonlight-stream/moonlight-qt/releases)
- [Snap (for Ubuntu-based Linux distros)](https://snapcraft.io/moonlight)
- [Flatpak (for other Linux distros)](https://flathub.org/apps/details/com.moonlight_stream.Moonlight)
- [AppImage](https://github.com/moonlight-stream/moonlight-qt/releases)
- [Raspberry Pi 4 and 5](https://github.com/moonlight-stream/moonlight-docs/wiki/Installing-Moonlight-Qt-on-Raspberry-Pi-4)
- [Generic ARM 32-bit and 64-bit Debian packages](https://github.com/moonlight-stream/moonlight-docs/wiki/Installing-Moonlight-Qt-on-ARM%E2%80%90based-Single-Board-Computers) (not for Raspberry Pi)
- [Experimental RISC-V Debian packages](https://github.com/moonlight-stream/moonlight-docs/wiki/Installing-Moonlight-Qt-on-RISC%E2%80%90V-Single-Board-Computers)
- [NVIDIA Jetson and Nintendo Switch (Ubuntu L4T)](https://github.com/moonlight-stream/moonlight-docs/wiki/Installing-Moonlight-Qt-on-Linux4Tegra-(L4T)-Ubuntu)

### Nightly Builds
- [Downloads](https://nightly.link/moonlight-stream/moonlight-qt/workflows/build/master)

#### Special Thanks

[![Hosted By: Cloudsmith](https://img.shields.io/badge/OSS%20hosting%20by-cloudsmith-blue?logo=cloudsmith&style=flat-square)](https://cloudsmith.com)

Hosting for Moonlight's Debian and L4T package repositories is graciously provided for free by [Cloudsmith](https://cloudsmith.com).

## Building

### Windows Build Requirements
* Qt 6.11 SDK or later (earlier versions may work but are not officially supported)
* [Visual Studio 2026](https://visualstudio.microsoft.com/downloads/) (Community edition is fine)
* Select **MSVC** option during Qt installation. MinGW is not supported.
* [7-Zip](https://www.7-zip.org/) (only if building installers for non-development PCs)
* Graphics Tools (only if running debug builds)
  * Install "Graphics Tools" in the Optional Features page of the Windows Settings app.
  * Alternatively, run `dism /online /add-capability /capabilityname:Tools.Graphics.DirectX~~~~0.0.1.0` and reboot.

### macOS Build Requirements
* Qt 6.11 SDK or later (earlier versions may work but are not officially supported)
* Xcode 15 or later (earlier versions may work but are not officially supported)
* [create-dmg](https://github.com/sindresorhus/create-dmg) (only if building DMGs for use on non-development Macs)

### Linux/Unix Build Requirements
* Qt 6 is recommended, but Qt 5.12 or later is also supported (replace `qmake6` with `qmake` when using Qt 5).
* GCC or Clang
* FFmpeg 4.0 or later
* Install the required packages:
  * Debian/Ubuntu:
    * Base Requirements: `libegl1-mesa-dev libgl1-mesa-dev libopus-dev libsdl2-dev libsdl2-ttf-dev libssl-dev libavcodec-dev libavformat-dev libswscale-dev libva-dev libvdpau-dev libxkbcommon-dev wayland-protocols libdrm-dev libexpat1-dev`
    * Qt 6 (Recommended): `qt6-base-dev qt6-declarative-dev libqt6svg6-dev qt6-wayland qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtquick-layouts qml6-module-qtqml-workerscript qml6-module-qtquick-window qml6-module-qtquick`
    * Qt 5: `qtbase5-dev qt5-qmake qtdeclarative5-dev qtquickcontrols2-5-dev qml-module-qtquick-controls2 qml-module-qtquick-layouts qml-module-qtquick-window2 qml-module-qtquick2 qtwayland5`
  * RedHat/Fedora (RPM Fusion repo required):
    * Base Requirements: `openssl-devel SDL2-devel SDL2_ttf-devel ffmpeg-devel libva-devel libvdpau-devel opus-devel pulseaudio-libs-devel alsa-lib-devel libdrm-devel expat-devel`
    * Qt 6 (Recommended): `qt6-qtsvg-devel qt6-qtdeclarative-devel`
    * Qt 5: `qt5-qtsvg-devel qt5-qtquickcontrols2-devel`
* Building the Vulkan renderer requires a `libplacebo-dev`/`libplacebo-devel` version of at least v7.349.0 and FFmpeg 6.1 or later.

### Steam Link Build Requirements
* [Steam Link SDK](https://github.com/ValveSoftware/steamlink-sdk) cloned on your build system
* STEAMLINK_SDK_PATH environment variable set to the Steam Link SDK path

**Steam Link Hardware Limitations**  
Moonlight builds for Steam Link are subject to hardware limitations of the Steam Link device:
* Maximum resolution: **1080p (1920x1080)**
* Maximum framerate: **60 FPS**
* Maximum video bitrate: **40 Mbps**
* **HDR streaming is not supported** on the original hardware

### Docker containers
If you want to use Docker for building, look at [this repo](https://github.com/cgutman/moonlight-packaging) containing canonical containers
for different architectures, which handle building deps and extra linking for you.

### Build Setup Steps
1. Install the latest Qt SDK (and optionally, the Qt Creator IDE) from https://www.qt.io/download
    * You can install Qt via Homebrew on macOS, but you will need to use `brew install qt --with-debug` to be able to create debug builds of Moonlight.
    * You may also use your Linux distro's package manager for the Qt SDK as long as the packages are Qt 5.12 or later.
    * This step is not required for building on Steam Link, because the Steam Link SDK includes Qt 5.14.
2. Download submodules and dependencies
    * Run `git submodule update --init --recursive` from within `moonlight-qt/`.
    * On Windows and macOS, you must also run `setup-deps.ps1` (Windows) or `setup-deps.py` (macOS).
    * Perform these steps each time you pull new changes from the Git repository.
3. Open the project in Qt Creator or build from qmake on the command line.
    * To build a binary for use on non-development machines, use the scripts in the `scripts` folder.
        * For Windows builds, use `scripts\build-arch.bat` and `scripts\generate-bundle.bat`. Execute these scripts from the root of the repository within a Qt command prompt. Ensure  7-Zip binary directory is on your `%PATH%`.
        * For macOS builds, run `bash scripts/generate-dmg.sh Release` from the repository root with Qt's `bin` directory on `PATH`. Apple Silicon is the default. Set `RENDERSEAT_MAC_ARCH=universal` for the dual-architecture package. Preview builds can provide `RENDERSEAT_BUILD_REVISION` to record a revision that includes the intended local patches.
        * For Steam Link builds, run `scripts/build-steamlink-app.sh` from the root of the repository.
    * To build from the command line for development use on macOS or Linux, run `qmake6 moonlight-qt.pro` then `make debug` or `make release`.
        * The final binary will be placed in `app/moonlight`.
    * To create an embedded build for a single-purpose device, use `qmake6 "CONFIG+=embedded" moonlight-qt.pro` and build normally.
        * This build will lack windowed mode, Discord/Help links, and other features that don't make sense on an embedded device.
        * For platforms with poor GPU performance, add `"CONFIG+=gpuslow"` to prefer direct KMSDRM rendering over GL/Vulkan renderers. Direct KMSDRM rendering can use dedicated YUV/RGB conversion and scaling hardware rather than slower GPU shaders for these operations.

## Contribute
1. Fork us
2. Write code
3. Send Pull Requests

Check out our [website](https://moonlight-stream.org) for project links and information.
