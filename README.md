# DotMatrix OS

A tiny Linux that boots straight into a fullscreen dot-matrix system monitor. Pure black, LED-dot aesthetic, no desktop, no shell prompt. Shows the date, time and live system usage, and can be pointed at another machine to display that machine's stats instead. Boots from USB and can overwrite an existing system.

Built on Alpine Linux. Runs from RAM in roughly 100MB. The display is a native C + SDL2 program drawing directly on the framebuffer (KMS/DRM), no X11 or Wayland.

## Layout

```
dashboard/   the display program (C + SDL2 + KMS/DRM, custom 5x7 dot font)
agent/       the stats agent (zero-dependency C HTTP server, serves /stats JSON)
config/      dashboard.conf (theme, grid, widgets, remote host)
build/       ISO build pipeline (Docker), mkimage profile, overlay, qemu runner
overlay/     reserved
```

## How the "link to another computer" works

The display polls a stats agent that serves the machine's stats as JSON on port 9444.

- **Show this machine:** it runs `dm-agent` locally.
- **Show a Mac or Windows PC next to it (automatic):** run the cross-platform agent
  from `agent-x/` on that machine. It advertises itself over mDNS/Bonjour, and the
  DotMatrix box discovers it and switches to its stats within a few seconds. No IP
  addresses, no config. Quit the agent and the display falls back to its own stats.
  This is the default (`remote_host = auto`).
- **Pin a specific machine:** set `remote_host` to its IP in the config (or via
  `dm-config`).

The `auto` discovery is handled on the device by `dm-discover` (mDNS browse via
avahi) writing the found address to `/run/dotmatrix/remote`, which the dashboard
reads each poll. See `agent-x/README.md` for the Mac/Windows agent.

## Building the ISO

Needs Docker (with x86_64 emulation) and, for testing, qemu. Both already handled
on the dev mac.

```
build/build.sh        # compiles binaries, builds hybrid BIOS+UEFI ISO -> build/out/*.iso
build/run-qemu.sh     # boots the ISO in qemu to verify
```

The build is emulated x86_64, so it is slow (download + squashfs under emulation).

## Putting it on hardware

1. Write the ISO to a USB stick:
   ```
   sudo dd if=build/out/dotmatrix-*.iso of=/dev/diskN bs=4m && sync
   ```
2. Boot the target machine from USB. It comes up straight into the dashboard.
3. To overwrite the machine's internal disk and install permanently, switch to a
   text console (Alt+F2, login as root) and run:
   ```
   dm-install
   ```
   It lists disks, asks which to ERASE, and installs DotMatrix to it.

Running purely from the USB is non-destructive; `dm-install` is the only thing that
touches the internal disk, and it asks for explicit confirmation.

## Customising the display

Everything on screen is a widget on a grid. Edit `config/dashboard.conf` (or
`/etc/dotmatrix/dashboard.conf` on the device), or arrange it live on the device.

### On-screen arrange mode

Press `E` on the dashboard to enter arrange mode. A grid appears and the selected
widget is outlined.

| key | action |
|-----|--------|
| `Tab` | select next widget |
| arrows | move widget (snaps to grid) |
| `[` `]` | narrower / wider |
| `+` `-` | bigger / smaller dots |
| `T` | cycle widget type |
| `C` | cycle colour (on / dim / accent / off) |
| `A` | cycle alignment (left / centre / right) |
| `I` | add a widget |
| `X` | delete selected widget |
| `G` | toggle snap-to-grid |
| `S` | save layout to config |
| `E` / `Esc` | leave arrange mode |

Mouse works too: drag widgets (snaps on release), scroll wheel resizes dots.

### Config format

Global keys:

```
remote_host = 127.0.0.1     # or another machine's IP
remote_port = 9444
poll_ms = 1000
clock_24h = 1               # 1 = 24-hour, 0 = 12-hour (AM/PM)
show_off_dots = 1           # draw the unlit "off" LED grid behind text
grid_cols = 32
grid_rows = 18
snap = 1
color_bg = #000000
color_on = #ebebeb
color_off = #161616
color_accent = #d84040
color_dim = #787878
```

Each widget is one line:

```
widget = type=clock; pos=4,3; size=24,5; scale=4; color=on; align=center
```

- `pos` / `size` are in grid cells (`grid_cols` x `grid_rows`).
- `scale` is the dot size multiplier.
- `color` is one of `on dim accent off`.
- `align` is one of `left center right`.
- `text=...` sets the label for `type=text`.

### Widget types

Time: `clock` `clock_hm` `seconds` `ampm` `date` `day` `daynum` `month` `year`

System: `host` `ip` `kernel` `uptime` `cores` `procs` `temp`

Metrics (value / percent / bar variants):
`cpu` `cpu_pct` `cpu_bar`
`mem` `mem_pct` `mem_bar`
`disk` `disk_pct` `disk_bar`
`net` `net_down` `net_up`
`load` `load1`

Custom: `text`

## Keys on the running device

- `E` arrange mode, `Q` quit dashboard (it relaunches automatically).
- Alt+F2 / Alt+F3 give text consoles (login root) for `dm-config`, `dm-install`, SSH, etc.
- `dm-config` quick setup for remote host and clock format.
