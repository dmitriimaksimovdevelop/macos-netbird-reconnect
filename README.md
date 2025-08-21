# netbird-reconnectd (macOS)

A tiny macOS daemon that listens for system wake events and forces a clean NetBird VPN reconnect:

```
wake → netbird down → short delay → netbird up --enable-lazy-connection → status
```

The program uses IOKit power notifications and `posix_spawn` (no shell). All output is appended to `/tmp/netbird-reconnectd.log`.

---

## How it works

- Registers a power notification callback with `IORegisterForSystemPower`.
- On wake (`kIOMessageSystemHasPoweredOn`), runs:
  1. `netbird down`
  2. waits a few seconds (default: 5)
  3. `netbird up --enable-lazy-connection` with `NB_ENABLE_EXPERIMENTAL_LAZY_CONN=true`
  4. `netbird status`
- Everything (including child processes’ stdout/stderr) is logged to `/tmp/netbird-reconnectd.log`.

---

## Requirements

- macOS 11+ (Intel or Apple Silicon).
- NetBird CLI installed (via Homebrew or otherwise):
  - Intel default: `/usr/local/bin/netbird`
  - Apple Silicon default: `/opt/homebrew/bin/netbird`
- Xcode Command Line Tools or any recent `clang`/`cmake`.

Check where NetBird lives:

```bash
which netbird
```

If it’s not `/usr/local/bin/netbird`, edit the `NETBIRD` constant in `netbird-reconnectd.c`.

---

## Build

### Option A — clang one-liner

```bash
clang -O2 -Wall -Wextra netbird-reconnectd.c -o netbird-reconnectd   -framework IOKit -framework CoreFoundation
```

### Option B — CMake (recommended / CLion)

```bash
cmake -S . -B build
cmake --build build --config Release
# Result: build/netbird-reconnectd
```

> If you use CLion, just open the project, let it generate the default CMake profile, and build the `netbird-reconnectd` target.

---

## Configuration

Open `netbird-reconnectd.c` and adjust:

- `NETBIRD`: absolute path to the NetBird binary.
- `SLEEP_BEFORE_UP_SEC`: seconds to wait after wake before `up`.

Rebuild after changes.

---

## Running manually

```bash
./netbird-reconnectd
tail -f /tmp/netbird-reconnectd.log
```

Stop with `Ctrl+C` in that terminal.

---

## Install as a LaunchAgent (per-user)

This runs when you log in and continues in the background.

1. **Place the binary**

```bash
mkdir -p ~/bin
cp build/netbird-reconnectd ~/bin/netbird-reconnectd
chmod +x ~/bin/netbird-reconnectd
```

2. **Create the plist**

Save as `~/Library/LaunchAgents/com.netbird.reconnectd.plist`:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN"
 "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
  <dict>
    <key>Label</key>
    <string>com.netbird.reconnectd</string>

    <key>ProgramArguments</key>
    <array>
      <string>/Users/USERNAME/bin/netbird-reconnectd</string>
    </array>

    <key>RunAtLoad</key>
    <true/>

    <key>KeepAlive</key>
    <false/>

    <!-- Optional: launchd logs (the app itself logs to /tmp/netbird-reconnectd.log) -->
    <key>StandardOutPath</key>
    <string>/tmp/netbird-reconnectd.launchd.out.log</string>
    <key>StandardErrorPath</key>
    <string>/tmp/netbird-reconnectd.launchd.err.log</string>

    <key>ProcessType</key>
    <string>Background</string>
  </dict>
</plist>
```

> Replace `/Users/USERNAME/bin/netbird-reconnectd` with your **absolute** path.

Validate the plist:

```bash
plutil -lint ~/Library/LaunchAgents/com.netbird.reconnectd.plist
```

3. **Load, enable, start**

```bash
launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.netbird.reconnectd.plist
launchctl enable gui/$(id -u)/com.netbird.reconnectd
launchctl kickstart -k gui/$(id -u)/com.netbird.reconnectd
```

4. **Verify**

```bash
launchctl print gui/$(id -u)/com.netbird.reconnectd | head -n 50
tail -f /tmp/netbird-reconnectd.log
```

You should see `netbird-reconnectd starting (pid=...)` and, after a sleep/wake cycle, the reconnect sequence.

---

## Update / Reload

When you update the binary or plist, do:

```bash
launchctl bootout gui/$(id -u)/com.netbird.reconnectd || true
launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.netbird.reconnectd.plist
launchctl enable gui/$(id -u)/com.netbird.reconnectd
launchctl kickstart -k gui/$(id -u)/com.netbird.reconnectd
```

---

## Uninstall

```bash
launchctl bootout gui/$(id -u)/com.netbird.reconnectd || true
rm -f ~/Library/LaunchAgents/com.netbird.reconnectd.plist
rm -f ~/bin/netbird-reconnectd
```

---

## Troubleshooting

- **`Bootstrap failed: 5: Input/output error`**
  - The most common cause is an invalid plist or a `ProgramArguments` path that doesn’t exist.
  - Fix the absolute path in the plist, ensure the binary is executable, then `bootout` and `bootstrap` again.
  - Always validate with `plutil -lint` before bootstrapping.

- **No log file at `/tmp/netbird-reconnectd.log`**
  - Run the binary manually to see immediate errors.
  - Confirm the `NETBIRD` path in the source matches your system.
  - Check permissions on `/tmp`.

- **`Exec format error` on Apple Silicon**
  - Ensure you built an ARM64 binary (`clang` on Apple Silicon does this by default).
  - Don’t try to run an Intel-only binary on ARM without Rosetta (and vice versa).

- **NetBird not found**
  - Verify the actual path: `which netbird`.
  - Update `NETBIRD` in the source, rebuild, redeploy the binary.

- **Agent doesn’t start at login**
  - Ensure the plist is in `~/Library/LaunchAgents/` (not LaunchDaemons).
  - `RunAtLoad` must be `true`.
  - Re-run the load sequence (`bootout` → `bootstrap` → `enable` → `kickstart`).

---

## Security notes

- No shell is invoked; arguments/env are passed directly to `posix_spawn`.
- Logs go to `/tmp/netbird-reconnectd.log`; rotate if needed.
- Consider code signing if distributing to other machines.

---

## License

MIT — see `LICENSE`.
