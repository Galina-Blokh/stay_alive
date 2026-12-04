# Stay Alive

Stay Alive is a lightweight native app for macOS and Windows that keeps your screen
awake during presentations, calls, and downloads. Click the power button to turn it
green and keep the display on. Click again to restore normal idle sleep.

**[Read the public project retrospective](https://galina-blokh.github.io/stay_alive/)** for
delivery and backlog charts, every pull request and workflow run, architecture,
release tests, contributor credits, lessons, and the itemized AI cost ledger.

[View live PR activity](https://galina-blokh.github.io/stay_alive/#live-pr-activity) · [Explore the 11 release plots](https://galina-blokh.github.io/stay_alive/#plots) · [Read the findings](https://galina-blokh.github.io/stay_alive/#insights) · [Open the read-only report in Claude Artifacts](https://claude.ai/artifact/E4KKmTAtDsNcLASZHvcT3A)

[Windows setup and usage](#windows-11-x64) · [macOS setup and usage](#macos-requirements) · [Folder structure](#folder-structure) · [Architecture](#architecture) · [Build report](docs/build-report.md)

## Windows 11 (x64)

Run `StayAlive.exe` as a standard user. The whole window is one power button, about
3 cm × 3 cm on displays that report their physical pixel density. Click anywhere on
the grey face to turn it green and keep the display and computer awake. Click again
to switch it off. Drag the face to move it. The default mode uses no polling timer.
Manual sleep, screen savers, and organizational lock policies still apply.

Right-click the button or tray icon for **Move and click the mouse when idle**.
This option starts unchecked and enables a one-minute timer while the power button is on. After
50 seconds of inactivity it moves the pointer one pixel and back, then clicks the primary
mouse button at that spot. Park the pointer somewhere harmless. It skips recent activity,
held mouse buttons or modifiers, the app's window, the taskbar, menus, presentation mode,
and a locked session. Windows can block simulated input in elevated applications.

Choose **Hide to tray**, press Escape, or close with Alt+F4 to keep the app in the
notification area. Click its icon to reopen it, or right-click for **Open**,
**Turn on/off**, and **Quit**. Windows may place the icon
under the taskbar's hidden-icons arrow. Launching the executable again also reopens
the existing window. Quit releases the power request and exits. If Windows cannot
register the tray icon, closing the window or choosing **Hide to tray** exits the app.

### Build on Windows

Install the Visual Studio C++ Build Tools with the **Desktop development with C++**
workload, x64 MSVC tools, and a Windows SDK. From PowerShell at the repository root run:

```powershell
.\windows\build.ps1
.\build\StayAlive.exe
```

The build produces a standalone x64 release executable with the C++ runtime linked
statically. You can copy it to another Windows 11 x64 PC. To uninstall, quit it and
delete the executable.

To measure the release build, quit any running copy and run
`python windows/tests/measure.py` from an interactive Windows desktop with Python 3
and `psutil` installed. It samples CPU time and private memory in the tray for five
minutes per mouse mode. The test provides a click target and filters Stay Alive's
tagged mouse events outside it. The report includes the number of clicks received.

## macOS requirements

- macOS 13 (Ventura) or later
- Swift compiler: Xcode or the Command Line Tools (`xcode-select --install`)

## macOS installation

```sh
git clone https://github.com/Galina-Blokh/stay_alive.git
cd stay_alive
./build.sh
```

`build.sh` compiles the app, generates its icon, signs it locally and installs it to
`~/Applications/Stay Alive.app`.

Open it from Finder (`~/Applications`), Spotlight or Launchpad. To keep it handy, right-click
its Dock icon while it runs and choose **Options → Keep in Dock**. Re-running `build.sh` updates
the app in place, so the Dock pin keeps working.

## macOS usage

| Button | Status text | What happens |
|---|---|---|
| Green | Screen stays on | The display won't dim or sleep from inactivity |
| Grey | Off — normal sleep | Your normal Energy / Lock Screen settings apply |

- While green, every 60 s the app nudges the mouse 1 px and clicks at the cursor position, but
  only if you haven't touched the keyboard or mouse for 50 s. Apps that use local input to
  detect inactivity may register this as activity. It needs **Accessibility** permission (System Settings →
  Privacy & Security → Accessibility); the app asks the first time you turn it on. Without it,
  only the screen-awake part works.
- Park the cursor somewhere harmless (e.g. an empty desktop area) since it will click there. It never clicks on its own window, so leaving the cursor on the
  power button is safe.
- Closing the window keeps the app (and its current state) running; click the Dock icon to
  bring it back.
- Quitting the app (**⌘Q**) always turns it off, so your Mac goes back to normal sleep.
- It does **not** stop sleep when you close the lid, and it doesn't block a manual lock or sleep.

## How it works on macOS

While it's on, the app holds a macOS power assertion of type
`PreventUserIdleDisplaySleep` (IOKit), the same mechanism video players use. Turning it off or
quitting releases the assertion. Nothing is changed in System Settings and nothing runs in the
background once the app quits.

A power assertion keeps the display awake. To generate mouse activity, a 60 s timer posts
events through Quartz (`CGEvent`): a 1 px move and back, then a left click at the cursor. It skips the tick if
you were active in the last 50 s and does nothing without Accessibility permission. The timer
stops when you switch the button to grey or quit.

To see the assertion while it's on:

```sh
pmset -g assertions | grep "Stay Alive"
```

## Keep the Accessibility permission across rebuilds

By default `build.sh` signs the app ad hoc, and macOS ties the Accessibility permission to that
exact build: after every rebuild the switch in System Settings still looks on but no longer
applies. Create a local signing certificate once and `build.sh` will use it automatically:

```sh
# Runs in a temporary folder inside a subshell, so your current directory is unchanged.
# Uses macOS's built-in /usr/bin/openssl, whose .p12 format Keychain imports directly.
(
cd "$(mktemp -d)" || exit 1
cat > stayalive-cert.cnf <<'CNF'
[req]
distinguished_name=dn
x509_extensions=ext
prompt=no
[dn]
CN=Stay Alive Local Signing
[ext]
basicConstraints=critical,CA:false
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
CNF
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -keyout k.pem -out c.pem -days 3650 -config stayalive-cert.cnf &&
/usr/bin/openssl pkcs12 -export -inkey k.pem -in c.pem -out id.p12 -passout pass:stayalive &&
security import id.p12 -k ~/Library/Keychains/login.keychain-db -P stayalive -T /usr/bin/codesign
rm -f k.pem c.pem id.p12 stayalive-cert.cnf
)
```

Then run `./build.sh`, remove every "Stay Alive" entry under Privacy & Security →
Accessibility, add `~/Applications/Stay Alive.app` again and switch it on. (The **+** picker
opens the main Applications folder; press ⌘⇧G and paste `~/Applications/Stay Alive.app`.)
The first build asks to let `codesign` use the key; choose **Always Allow**. From then on
rebuilds keep the permission.

## Uninstall on macOS

Quit the app and delete `~/Applications/Stay Alive.app`.

## How the report updates

Opening or reopening a pull request, pushing more commits to it, editing it, changing its draft status, or closing or merging it triggers a GitHub Actions deployment. The same report URL shows the new numbers after the deployment finishes. The live section counts all open, merged, and closed-without-merge PRs, plots cumulative merges, compares the 12 newest PRs by change size, time to merge, files, and commits, and lists the 25 most recently updated PRs. Each publication links to its workflow run. [Live PR activity](https://galina-blokh.github.io/stay_alive/#live-pr-activity) · [Publication history](https://github.com/Galina-Blokh/stay_alive/actions/workflows/project-report.yml)

The release plots, benchmark measurements, and model usage ledger retain their dated cutoffs. Each deployment also creates a self-contained edition with embedded graphics. The Claude Artifact cover links to the live report. [Latest self-contained edition](https://galina-blokh.github.io/stay_alive/claude-report.html)

## Folder structure

```text
stay_alive/
├── README.md
├── StayAlive.swift               macOS app, power assertion, and idle mouse handling
├── build.sh                      Builds, signs, and installs the macOS app
├── make_icon.swift               Draws the macOS app icon
├── .github/workflows/project-report.yml    Builds and publishes the live report
├── scripts/                      Fetches PR data, renders charts, and bundles the report
├── docs/
│   ├── build-report.md           Build history, design decisions, and verification results
│   ├── delivery.json             Public GitHub records behind the retrospective
│   ├── index.html                Public project report on GitHub Pages
│   ├── plots/                    Delivery, backlog, merge time, commit, AI, and resource plots
│   ├── report.css                Screen and print styles for the report
│   ├── report.js                 Local chart, search, and theme controls
│   └── usage.csv                 Project usage records and list-price calculations
├── windows/
│   ├── StayAlive.cpp             Windows UI, tray, power request, and idle mouse handling
│   ├── StayAlive.rc              Dialog template, icon resources, and embedded manifest
│   ├── resource.h                Dialog, control, icon, and menu command IDs
│   ├── StayAlive.manifest        Windows privileges and display scaling settings
│   ├── on.ico                    Active icon
│   ├── off.ico                   Inactive icon
│   ├── build.ps1                 Builds the portable Windows executable
│   └── tests/
│       └── measure.py            Measures CPU, private memory, power state, and mouse events
└── build/                        Generated locally by the build scripts
```

The Windows build writes `build/StayAlive.exe`. The macOS build installs
`~/Applications/Stay Alive.app`.

## Architecture

Each platform has its own native executable. On both platforms, turning the button
on asks the operating system to keep the display awake. Turning it off or quitting
releases that request. Where mouse activity is enabled, a timer checks once a minute
and skips the nudge and click if there was input in the last 50 seconds.

```mermaid
flowchart TB
    subgraph mac["macOS · Swift"]
        macUI["SwiftUI power button"] --> awake["Awake controller"]
        awake --> assertion["IOKit display sleep assertion"]
        awake --> macTimer["Idle timer while on"]
        macTimer -->|"Idle and Accessibility permitted"| quartz["Quartz mouse events"]
    end
    subgraph win["Windows · C++"]
        winUI["Win32 power button and tray menu"] --> loop["UI thread and message loop"]
        loop --> power["SetThreadExecutionState"]
        loop -->|"On and mouse activity selected"| winTimer["Idle timer"]
        winTimer -->|"Idle and safe to click"| input["SendInput mouse events"]
    end
```
