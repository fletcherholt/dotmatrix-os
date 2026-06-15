# DotMatrix agent (Mac / Windows)

Run this on a Mac or Windows PC and your DotMatrix display will automatically show
that machine's stats. No IP addresses, no config. The agent advertises itself over
mDNS/Bonjour and the DotMatrix box finds it on the same network.

## Use it

1. Download the right file from `dist/`:
   - Mac: `dotmatrix-agent-mac` (universal, Apple Silicon + Intel)
   - Windows: `dotmatrix-agent-windows.exe`
2. Run it and leave it running:
   - Mac: first time, right-click the file and choose Open (unsigned binary, so
     Gatekeeper needs one confirmation), or in Terminal: `./dotmatrix-agent-mac`
   - Windows: double-click; if SmartScreen warns, choose More info then Run anyway.
3. On the same network, the DotMatrix display switches to this machine's stats
   within a few seconds. Quit the agent and it falls back to showing its own stats.

It serves the same data at `http://<this-machine>:9444/stats` if you want to point
something else at it.

## Build

```
./build-agents.sh
```

Cross-compiles for Mac (arm64 + amd64, combined with lipo) and Windows from a
Docker `golang` image. Output in `dist/`.

Pure Go (gopsutil for stats, grandcat/zeroconf for mDNS). No runtime to install.
