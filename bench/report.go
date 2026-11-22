package main

// Summaries of latency samples, the process sampler, and printing.

import (
	"fmt"
	"math"
	"os"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
)

type Summary struct {
	N    int     `json:"n"`
	Mean float64 `json:"mean"`
	P50  float64 `json:"p50"`
	P90  float64 `json:"p90"`
	P99  float64 `json:"p99"`
	Max  float64 `json:"max"`
}

func summarize(v []float64) Summary {
	if len(v) == 0 {
		return Summary{}
	}
	s := append([]float64(nil), v...)
	sort.Float64s(s)
	at := func(q float64) float64 { return s[min(len(s)-1, int(math.Ceil(q*float64(len(s))))-1)] }
	sum := 0.0
	for _, x := range s {
		sum += x
	}
	return Summary{N: len(s), Mean: sum / float64(len(s)), P50: at(0.5), P90: at(0.9), P99: at(0.99), Max: s[len(s)-1]}
}

func (s Summary) String() string {
	if s.N == 0 {
		return "no samples"
	}
	return fmt.Sprintf("p50 %s  p90 %s  p99 %s  max %s ms  (n=%d)", num(s.P50), num(s.P90), num(s.P99), num(s.Max), s.N)
}

func num(x float64) string {
	if x < 10 {
		return strconv.FormatFloat(x, 'f', 2, 64)
	}
	return strconv.FormatFloat(x, 'f', 0, 64)
}

func sortClients(c []*Client) { sort.Slice(c, func(i, j int) bool { return c[i].n < c[j].n }) }

// ---- processes ----

// Sampler reads each process's CPU time and resident memory from /proc twice a second.
type Sampler struct {
	mu    sync.Mutex
	procs []namedPid
	mk    struct {
		at  time.Time
		cpu []float64 // seconds of CPU at the mark
	}
	peakRSS []int64 // since the mark, KiB
}

type ProcResult struct {
	Name       string  `json:"name"`
	CPUPercent float64 `json:"cpu_percent"` // of one core
	PeakRSSMB  float64 `json:"peak_rss_mb"`
}

const clockTicks = 100 // USER_HZ, 100 on every Linux this runs on

func cpuSeconds(pid int) float64 {
	b, err := os.ReadFile(fmt.Sprintf("/proc/%d/stat", pid))
	if err != nil {
		return math.NaN()
	}
	s := string(b)
	f := strings.Fields(s[strings.LastIndexByte(s, ')')+2:]) // fields from 3 (state) on
	u, _ := strconv.ParseFloat(f[11], 64)                    // 14 utime
	k, _ := strconv.ParseFloat(f[12], 64)                    // 15 stime
	return (u + k) / clockTicks
}

func rssKiB(pid int) int64 {
	b, err := os.ReadFile(fmt.Sprintf("/proc/%d/status", pid))
	if err != nil {
		return 0
	}
	for _, line := range strings.Split(string(b), "\n") {
		if v, ok := strings.CutPrefix(line, "VmRSS:"); ok {
			n, _ := strconv.ParseInt(strings.Fields(v)[0], 10, 64)
			return n
		}
	}
	return 0
}

func startSampler(procs []namedPid) *Sampler {
	s := &Sampler{procs: procs, peakRSS: make([]int64, len(procs))}
	go func() {
		for range time.Tick(500 * time.Millisecond) {
			s.mu.Lock()
			for i, p := range s.procs {
				s.peakRSS[i] = max(s.peakRSS[i], rssKiB(p.pid))
			}
			s.mu.Unlock()
		}
	}()
	return s
}

func (s *Sampler) mark() {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.mk.at = time.Now()
	s.mk.cpu = make([]float64, len(s.procs))
	for i, p := range s.procs {
		s.mk.cpu[i] = cpuSeconds(p.pid)
		s.peakRSS[i] = rssKiB(p.pid)
	}
}

func (s *Sampler) since() []ProcResult {
	s.mu.Lock()
	defer s.mu.Unlock()
	elapsed := time.Since(s.mk.at).Seconds()
	var out []ProcResult
	for i, p := range s.procs {
		s.peakRSS[i] = max(s.peakRSS[i], rssKiB(p.pid))
		out = append(out, ProcResult{Name: p.name, CPUPercent: 100 * (cpuSeconds(p.pid) - s.mk.cpu[i]) / elapsed,
			PeakRSSMB: float64(s.peakRSS[i]) / 1024})
	}
	return out
}

// ---- printing ----

func printPhase(p PhaseResult) {
	fmt.Printf("== %s  (%.1f s", p.Name, p.Seconds)
	if p.OK+p.Failed > 0 {
		fmt.Printf(", %d ok, %d failed", p.OK, p.Failed)
	}
	fmt.Println(")")
	keys := make([]string, 0, len(p.Latency))
	for k := range p.Latency {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		fmt.Printf("   %-18s %s\n", k, p.Latency[k])
	}
	if c := p.Chat; c != nil {
		fmt.Printf("   chat sent %d, delivered %d of %d (%.2f%% lost)\n", c.Sent, c.Delivered, c.Expected, c.Lost)
		fmt.Printf("   %-18s %s\n", "chat delivery", c.Latency)
	}
	if p.StatusGap != nil {
		fmt.Printf("   %-18s %s\n", "status gap", *p.StatusGap)
	}
	fmt.Printf("   packets in %.0f/s, out %.0f/s, %.0f KiB/s in\n", p.PacketsIn, p.PacketsOut, p.KBIn)
	for _, pr := range p.Procs {
		fmt.Printf("   %-10s cpu %5.1f%%  peak rss %.0f MiB\n", pr.Name, pr.CPUPercent, pr.PeakRSSMB)
	}
}
