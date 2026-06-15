package main

import (
	"encoding/json"
	"fmt"
	gonet "net"
	"net/http"
	"os"
	"runtime"
	"time"

	"github.com/grandcat/zeroconf"
	"github.com/shirou/gopsutil/v3/cpu"
	"github.com/shirou/gopsutil/v3/disk"
	"github.com/shirou/gopsutil/v3/host"
	"github.com/shirou/gopsutil/v3/load"
	"github.com/shirou/gopsutil/v3/mem"
	psnet "github.com/shirou/gopsutil/v3/net"
)

const port = 9444

type sizePair struct {
	Used  uint64 `json:"used"`
	Total uint64 `json:"total"`
}
type netObj struct {
	Rx uint64 `json:"rx"`
	Tx uint64 `json:"tx"`
}
type stats struct {
	Host   string     `json:"host"`
	IP     string     `json:"ip"`
	Kernel string     `json:"kernel"`
	Time   int64      `json:"time"`
	Uptime uint64     `json:"uptime"`
	Cores  int        `json:"cores"`
	Procs  int        `json:"procs"`
	Temp   float64    `json:"temp"`
	CPU    float64    `json:"cpu"`
	Mem    sizePair   `json:"mem"`
	Disk   sizePair   `json:"disk"`
	Net    netObj     `json:"net"`
	Load   [3]float64 `json:"load"`
}

var (
	prevRx, prevTx uint64
	prevNetAt      time.Time
)

func primaryIP() string {
	addrs, err := gonet.InterfaceAddrs()
	if err != nil {
		return ""
	}
	for _, a := range addrs {
		if ipnet, ok := a.(*gonet.IPNet); ok && !ipnet.IP.IsLoopback() {
			if ip4 := ipnet.IP.To4(); ip4 != nil {
				return ip4.String()
			}
		}
	}
	return ""
}

func collect() stats {
	var s stats
	s.Host, _ = os.Hostname()
	s.IP = primaryIP()
	s.Kernel = runtime.GOOS + " " + runtime.GOARCH
	s.Time = time.Now().Unix()
	if up, err := host.Uptime(); err == nil {
		s.Uptime = up
	}
	s.Cores = runtime.NumCPU()
	if info, err := host.Info(); err == nil {
		s.Procs = int(info.Procs)
	}
	if temps, err := host.SensorsTemperatures(); err == nil {
		for _, t := range temps {
			if t.Temperature > 0 {
				s.Temp = t.Temperature
				break
			}
		}
	}
	if pcts, err := cpu.Percent(0, false); err == nil && len(pcts) > 0 {
		s.CPU = pcts[0]
	}
	if vm, err := mem.VirtualMemory(); err == nil {
		s.Mem = sizePair{Used: vm.Used, Total: vm.Total}
	}
	if du, err := disk.Usage(rootPath()); err == nil {
		s.Disk = sizePair{Used: du.Used, Total: du.Total}
	}
	if io, err := psnet.IOCounters(false); err == nil && len(io) > 0 {
		rx, tx := io[0].BytesRecv, io[0].BytesSent
		now := time.Now()
		if !prevNetAt.IsZero() {
			dt := now.Sub(prevNetAt).Seconds()
			if dt > 0 {
				if rx >= prevRx {
					s.Net.Rx = uint64(float64(rx-prevRx) / dt)
				}
				if tx >= prevTx {
					s.Net.Tx = uint64(float64(tx-prevTx) / dt)
				}
			}
		}
		prevRx, prevTx, prevNetAt = rx, tx, now
	}
	if l, err := load.Avg(); err == nil {
		s.Load = [3]float64{l.Load1, l.Load5, l.Load15}
	}
	return s
}

func rootPath() string {
	if runtime.GOOS == "windows" {
		return "C:\\"
	}
	return "/"
}

func main() {
	collect()

	hostname, _ := os.Hostname()
	server, err := zeroconf.Register("DotMatrix "+hostname, "_dotmatrix._tcp", "local.", port, []string{"app=dotmatrix"}, nil)
	if err != nil {
		fmt.Println("mDNS advertise failed (stats still served directly):", err)
	} else {
		defer server.Shutdown()
	}

	http.HandleFunc("/stats", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		w.Header().Set("Access-Control-Allow-Origin", "*")
		json.NewEncoder(w).Encode(collect())
	})
	http.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "DotMatrix agent on %s. Stats at /stats\n", hostname)
	})

	fmt.Printf("DotMatrix agent running. This machine (%s) is now discoverable by your DotMatrix display.\n", hostname)
	fmt.Printf("Serving stats on http://0.0.0.0:%d/stats   (leave this running)\n", port)
	if err := http.ListenAndServe(fmt.Sprintf(":%d", port), nil); err != nil {
		fmt.Println("server error:", err)
		os.Exit(1)
	}
}
