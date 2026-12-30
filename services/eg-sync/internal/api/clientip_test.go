// Purpose: tests for client-address resolution (EG_SYNC_TRUSTED_PROXY), the
// IPv6 /64 bucket and the limiter's oldest-first eviction.
package api

import (
	"net/http/httptest"
	"net/netip"
	"testing"
	"time"
)

func TestClientAddr(t *testing.T) {
	s := New(Server{TrustedProxies: []netip.Prefix{netip.MustParsePrefix("172.18.0.0/16"), netip.MustParsePrefix("10.0.0.0/8")}})
	tests := []struct {
		name   string
		remote string
		xff    []string
		want   string
	}{
		{"no proxy, no header", "203.0.113.9:5000", nil, "203.0.113.9"},
		{"spoofed XFF from an untrusted peer is ignored", "203.0.113.9:5000", []string{"1.2.3.4"}, "203.0.113.9"},
		{"XFF via the trusted edge is used", "172.18.0.2:4000", []string{"198.51.100.7"}, "198.51.100.7"},
		{"client-forged left entries are skipped (rightmost untrusted wins)", "172.18.0.2:4000", []string{"6.6.6.6, 198.51.100.7"}, "198.51.100.7"},
		{"chain with extra trusted hops", "172.18.0.2:4000", []string{"6.6.6.6, 198.51.100.7, 10.1.1.1", "172.18.0.5"}, "198.51.100.7"},
		{"trusted peer without header", "172.18.0.2:4000", nil, "172.18.0.2"},
		{"garbled hop stops at last trusted", "172.18.0.2:4000", []string{"198.51.100.7, junk"}, "172.18.0.2"},
		{"ipv4-mapped peer", "[::ffff:203.0.113.9]:80", nil, "203.0.113.9"},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			r := httptest.NewRequest("POST", "/", nil)
			r.RemoteAddr = tc.remote
			for _, v := range tc.xff {
				r.Header.Add("X-Forwarded-For", v)
			}
			if got := s.clientAddr(r).String(); got != tc.want {
				t.Fatalf("clientAddr = %s, want %s", got, tc.want)
			}
		})
	}
}

func TestClientKeyIPv6By64(t *testing.T) {
	s := New(Server{})
	key := func(remote string) string {
		r := httptest.NewRequest("POST", "/", nil)
		r.RemoteAddr = remote
		return s.clientKey(r)
	}
	a, b, c := key("[2001:db8:1:2::1]:1"), key("[2001:db8:1:2:ffff::9]:1"), key("[2001:db8:1:3::1]:1")
	if a != b || a != "2001:db8:1:2::/64" {
		t.Fatalf("same /64 gave %q and %q", a, b)
	}
	if a == c {
		t.Fatal("different /64s share a bucket")
	}
	if got := key("192.0.2.1:9"); got != "192.0.2.1" {
		t.Fatalf("ipv4 key = %q", got)
	}
}

func TestIPLimiterEvictsOldest(t *testing.T) {
	c := &clock{t: time.Unix(1_800_000_000, 0)}
	l := newIPLimiter(1, c.now)
	l.max = 2
	if _, ok := l.allow("a"); !ok {
		t.Fatal("a first")
	}
	c.add(time.Second)
	l.allow("b")
	c.add(time.Second)
	l.allow("c") // cap reached: "a" (oldest) is evicted, "b" kept
	if _, ok := l.allow("b"); ok {
		t.Fatal("b lost its count; the map was wiped instead of evicting the oldest")
	}
	if _, ok := l.allow("a"); !ok {
		t.Fatal("a should have been evicted and start fresh")
	}
	if l.order.Len() > l.max {
		t.Fatalf("limiter holds %d entries, cap %d", l.order.Len(), l.max)
	}
	// A window ends 60 s after it began.
	c.add(time.Minute)
	if _, ok := l.allow("b"); !ok {
		t.Fatal("b still limited after its window ended")
	}
}
