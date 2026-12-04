# How Stay Alive was built

[Read the public project retrospective](https://galina-blokh.github.io/stay_alive/) for
the delivery history, PR cycle times, quality checks, contributor roles, AI costs,
lessons, and the searchable GitHub records supporting the analysis.

### How the public copies refresh

When a pull request is opened or changes, GitHub Actions reads the PR metadata,
rebuilds the charts, and publishes both the website and a single-file HTML edition.
Pushes to `main`, manual runs, and a daily check also refresh Pages. The live section
links to the deployment that produced it. [Live PR activity](https://galina-blokh.github.io/stay_alive/#live-pr-activity) · [Standalone HTML](https://galina-blokh.github.io/stay_alive/claude-report.html)

The workflow supports mirroring updates to the Claude Artifact with a dedicated
cloud routine. Its fire URL is the Actions variable `CLAUDE_REPORT_TRIGGER_URL`
and its scoped token is the Actions secret `CLAUDE_REPORT_TRIGGER_TOKEN`.
Changes from this repository can trigger the mirror after deployment. Fork PRs
also appear on Pages and join the next main-branch or daily mirror check.
Identical reports share one notification. A manual run can retry a publication.
The routine checks the deployment listed in the HTML and publishes that edition
to the existing read-only Artifact.
Each copy links to the current Pages report. [Claude Artifact](https://claude.ai/artifact/E4KKmTAtDsNcLASZHvcT3A) · [Claude routine API](https://code.claude.com/docs/en/routines#add-an-api-trigger)

Stay Alive began as a macOS utility with one power button. The Windows port kept that
interaction and added a native notification-area icon. The two versions share a design
and repository. Each uses its own operating system's power and input APIs.
[Architecture diagram](../README.md#architecture)

## From the Mac app to the Windows port

| Stage | What changed and why |
|---|---|
| First macOS version | A SwiftUI button controlled an IOKit display-sleep assertion. The operating system could keep the display on without the app repeatedly polling for activity. [Initial commit](https://github.com/Galina-Blokh/stay_alive/commit/0eda940) |
| macOS mouse activity | A timer checked for idle input and used Quartz to nudge and click the mouse when Accessibility permission was granted. A later build change supported a stable local signing identity so that permission could survive rebuilds. [Mouse activity PR](https://github.com/Galina-Blokh/stay_alive/pull/2) · [Signing PR](https://github.com/Galina-Blokh/stay_alive/pull/3) |
| Windows port | Native C++ and Win32 produced a small executable. Its UI thread waits for window messages and holds a continuous power request while enabled. The one-minute mouse timer runs only when the power button and the mouse option are both on. [Windows port PR](https://github.com/Galina-Blokh/stay_alive/pull/4) |

The Windows design evolved from a dialog with a button and checkbox to a borderless
window whose entire face is clickable. Mouse settings moved into the button and tray
context menus. To target a 3 cm square, the app converts 30 mm to pixels using the
monitor's reported density. The resize code preserves the window center when crossing
monitors. A second launch reopens the existing instance.

## How the source becomes an app

Run the command for your platform from the repository root. The compilers and SDKs
are build-time requirements. [Setup instructions](../README.md)

| Platform | Command | Build steps | Output |
|---|---|---|---|
| macOS 13 or later, with Xcode Command Line Tools | `./build.sh` | `swiftc` compiles the app. The icon script draws a PNG, which the build resizes and compiles into an `.icns` icon. The script assembles the app bundle, signs it, and installs it for the current user. | `~/Applications/Stay Alive.app` |
| Windows 11 x64, with MSVC C++ tools and a Windows SDK | `.\windows\build.ps1` | `rc.exe` compiles the dialog, icons, and manifest. `cl.exe` compiles the C++17 source with size optimization and links the resources, Windows libraries, and static C++ runtime into one GUI executable. | `build/StayAlive.exe` |

The macOS script recreates the repository's `build/` directory. If you build both
platforms from a shared checkout, copy any Windows executable you want to keep before
running the Mac build.

## What the Windows release verified

The figures below came from the Windows 11 x64 release merged in PR #4. The test
kept the app hidden in the tray for five minutes per mode. Memory is peak **private
memory** after the first minute. CPU is the process's CPU time divided by elapsed
time, expressed as a percentage of one core. [Measurement script](../windows/tests/measure.py)

| Keep-awake mode | Peak private memory | CPU time | Average CPU |
|---|---:|---:|---:|
| Mouse activity off | 1.91 MiB | 0.000 s measured | 0.000% |
| Mouse activity on | 2.15 MiB | 0.281 s | 0.094% |

- The executable was **214,528 bytes (209.5 KiB)**. On a display reporting 242 × 241 DPI, the button
  and window had identical bounds of **286 × 285 pixels**, approximately **9.02 cm²**.
  Clicking any of the four corners toggled power.
- Windows reported both the display and system power requests while enabled. The
  aggregate flags returned to their starting values after switching off. Separate
  live UI checks covered hiding to the tray, reopening from its icon, launching a second
  copy, and quitting.
- The five-minute mouse-enabled sample recorded zero clicks. A separate test supplied
  a controlled idle interval and observed a real button press and release in a
  dedicated test window, with the pointer back at its starting pixel.
- The PC had one monitor. Crossings between monitors of different pixel densities
  were simulated. Actual dragging across two physical monitors remains unverified.

Codex implemented the Windows port. Claude Code, using Opus 5.5 at extra-high
effort, reviewed the plan and implementation and independently inspected the running app.
After the branch was pushed, Claude reviewed the GitHub PR diff before the merge.
The measurements in this report apply to Windows. [Posted code review](https://github.com/Galina-Blokh/stay_alive/pull/4#pullrequestreview-6186871730)
