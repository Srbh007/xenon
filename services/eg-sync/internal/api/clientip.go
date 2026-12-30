// Purpose: who is the client? Resolves the client address (X-Forwarded-For
// only from EG_SYNC_TRUSTED_PROXY peers, architecture.md §6.3), turns it into
// a rate-limit bucket (IPv6 by /64), and holds the in-memory per-IP limiter
// for the auth routes (no Redis, §9).
package api

import (
	"container/list"
	"net"
	"net/http"
	"net/netip"
	"strings"
	"sync"
	"time"
)

// clientAddr returns the client's address. The TCP peer is the answer
// unless it is a trusted proxy; then X-Forwarded-For is read right to left
// and the first address that is not a trusted proxy wins. Why rightmost:
// everything left of our own proxies' entries is written by the client and
// can be forged; the entry our edge appended is the only one we can trust.
func (s *Server) clientAddr(r *http.Request) netip.Addr {
	peer := parseAddr(r.RemoteAddr)
	if !peer.IsValid() || !s.trusted(peer) {
		return peer
	}
	var hops []string
	for _, v := range r.Header.Values("X-Forwarded-For") {
		hops = append(hops, strings.Split(v, ",")...)
	}
	last := peer
	for i := len(hops) - 1; i >= 0; i-- {
		a := parseAddr(strings.TrimSpace(hops[i]))
		if !a.IsValid() {
			// A garbled hop: nothing to its left can be trusted, so stop at
			// the last good trusted hop.
			return last
		}
		if !s.trusted(a) {
			return a
		}
		last = a
	}
	return last // every hop is one of our proxies
}

// trusted reports whether a is inside EG_SYNC_TRUSTED_PROXY.
func (s *Server) trusted(a netip.Addr) bool {
	for _, p := range s.TrustedProxies {
		if p.Contains(a) {
			return true
		}
	}
	return false
}

// parseAddr accepts "ip", "ip:port" and "[v6]:port"; IPv4-mapped IPv6 is
// unmapped so one client never gets two buckets.
func parseAddr(s string) netip.Addr {
	if ap, err := netip.ParseAddrPort(s); err == nil {
		return ap.Addr().Unmap()
	}
	if a, err := netip.ParseAddr(s); err == nil {
		return a.Unmap()
	}
	if host, _, err := net.SplitHostPort(s); err == nil {
		if a, err := netip.ParseAddr(host); err == nil {
			return a.Unmap()
		}
	}
	return netip.Addr{}
}

// clientKey is the bucket used by both the limiter and login_attempts.
// IPv6 is cut to its /64: one home or VM usually owns a whole /64, so
// per-address buckets would let it rotate addresses to dodge backoff.
func (s *Server) clientKey(r *http.Request) string {
	a := s.clientAddr(r)
	switch {
	case !a.IsValid():
		return "unknown"
	case a.Is6():
		p, err := a.Prefix(64)
		if err != nil {
			return a.String()
		}
		return p.String()
	default:
		return a.String()
	}
}

// ipLimiter gives each bucket its own one-minute window. Entries sit in a
// list ordered by window start, so when maxIPs is reached the oldest window
// is dropped (it's the closest to expiring anyway) instead of wiping every
// bucket at once, which would hand a flood a fresh allowance.
type ipLimiter struct {
	mu      sync.Mutex
	perMin  int
	now     func() time.Time
	max     int
	order   *list.List // of *ipEntry, oldest window first
	entries map[string]*list.Element
}

type ipEntry struct {
	key   string
	start int64 // unix seconds the window began
	count int
}

// maxIPs caps memory: ~100 B per entry, so ~5 MB at the cap.
const maxIPs = 50000

func newIPLimiter(perMin int, now func() time.Time) *ipLimiter {
	return &ipLimiter{perMin: perMin, now: now, max: maxIPs, order: list.New(), entries: map[string]*list.Element{}}
}

// allow counts one request for key and reports whether it fits; when it
// doesn't, it returns how long until key's window ends.
func (l *ipLimiter) allow(key string) (time.Duration, bool) {
	l.mu.Lock()
	defer l.mu.Unlock()
	now := l.now().Unix()
	// Expired windows at the front are dropped as we go.
	for f := l.order.Front(); f != nil && f.Value.(*ipEntry).start+60 <= now; f = l.order.Front() {
		delete(l.entries, f.Value.(*ipEntry).key)
		l.order.Remove(f)
	}
	el, ok := l.entries[key]
	if !ok {
		for l.order.Len() >= l.max {
			f := l.order.Front()
			delete(l.entries, f.Value.(*ipEntry).key)
			l.order.Remove(f)
		}
		el = l.order.PushBack(&ipEntry{key: key, start: now})
		l.entries[key] = el
	}
	e := el.Value.(*ipEntry)
	e.count++
	if e.count > l.perMin {
		return time.Duration(e.start+60-now) * time.Second, false
	}
	return 0, true
}
