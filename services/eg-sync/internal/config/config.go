// Package config reads eg-sync's settings from the EG_SYNC_* env vars of
// architecture.md §6.3.
//
// Purpose: fail fast at start-up when a secret is missing or too short, so a
// mis-deployed server never runs with a weak or empty key. Secret values are
// kept only in memory and never printed (rule R5).
package config

import (
	"errors"
	"fmt"
	"net/netip"
	"os"
	"strconv"
	"strings"
)

// Minimum secret lengths in bytes of the env value. §6.3 asks for 64 random
// bytes (JWT) and 32 (prelogin); encoded as hex or base64 those are longer
// still, so 32 is a floor that only rejects clearly weak values.
const (
	MinJWTSecretLen      = 32
	MinPreloginSecretLen = 32
)

// Config is the parsed environment.
type Config struct {
	Port           int
	DBPath         string
	JWTSecret      []byte
	PreloginSecret []byte
	// TrustedProxies are the peers (the nginx edge) allowed to name the
	// client through X-Forwarded-For. Empty: the socket address is the client.
	TrustedProxies []netip.Prefix
}

// String hides the secrets, so a stray log of the config can't leak them.
func (c Config) String() string {
	return fmt.Sprintf("Config{Port:%d DBPath:%q TrustedProxies:%v JWTSecret:[redacted] PreloginSecret:[redacted]}",
		c.Port, c.DBPath, c.TrustedProxies)
}

// Load reads the env through getenv (os.Getenv in main, a map in tests).
// It returns every problem at once so a deploy is fixed in one go.
func Load(getenv func(string) string) (Config, error) {
	var errs []string
	c := Config{Port: 8081, DBPath: "eg-sync.db"}

	if v := strings.TrimSpace(getenv("EG_SYNC_PORT")); v != "" {
		p, err := strconv.Atoi(v)
		if err != nil || p < 1 || p > 65535 {
			errs = append(errs, "EG_SYNC_PORT must be a port number 1-65535")
		} else {
			c.Port = p
		}
	}
	if v := strings.TrimSpace(getenv("EG_SYNC_DB_PATH")); v != "" {
		c.DBPath = v
	}

	if v := strings.TrimSpace(getenv("EG_SYNC_TRUSTED_PROXY")); v != "" {
		ps, err := ParseProxies(v)
		if err != nil {
			errs = append(errs, err.Error())
		} else {
			c.TrustedProxies = ps
		}
	}

	jwt := getenv("EG_SYNC_JWT_SECRET")
	pre := getenv("EG_SYNC_PRELOGIN_SECRET")
	switch {
	case jwt == "":
		errs = append(errs, "EG_SYNC_JWT_SECRET is not set")
	case len(jwt) < MinJWTSecretLen:
		errs = append(errs, fmt.Sprintf("EG_SYNC_JWT_SECRET is shorter than %d bytes", MinJWTSecretLen))
	}
	switch {
	case pre == "":
		errs = append(errs, "EG_SYNC_PRELOGIN_SECRET is not set")
	case len(pre) < MinPreloginSecretLen:
		errs = append(errs, fmt.Sprintf("EG_SYNC_PRELOGIN_SECRET is shorter than %d bytes", MinPreloginSecretLen))
	}
	// One key for two jobs would let a leak of either break both.
	if jwt != "" && jwt == pre {
		errs = append(errs, "EG_SYNC_JWT_SECRET and EG_SYNC_PRELOGIN_SECRET must differ")
	}
	if len(errs) > 0 {
		return Config{}, errors.New("config: " + strings.Join(errs, "; "))
	}
	c.JWTSecret = []byte(jwt)
	c.PreloginSecret = []byte(pre)
	return c, nil
}

// ParseProxies reads a comma-separated list of CIDRs (a bare IP counts as a
// single-address prefix). A typo must stop start-up: silently trusting
// nothing would put every client behind nginx into one backoff bucket, and
// trusting too much would let clients pick their own.
func ParseProxies(v string) ([]netip.Prefix, error) {
	var out []netip.Prefix
	for _, part := range strings.Split(v, ",") {
		part = strings.TrimSpace(part)
		if part == "" {
			continue
		}
		if p, err := netip.ParsePrefix(part); err == nil {
			// Client addresses are unmapped before the check (parseAddr),
			// so an IPv4-mapped prefix like ::ffff:10.0.0.0/104 would never
			// match. Unmap it to 10.0.0.0/8; a mapped prefix shorter than
			// /96 also covers real IPv6 space and is refused as a typo.
			if p.Addr().Is4In6() {
				if p.Bits() < 96 {
					return nil, fmt.Errorf("EG_SYNC_TRUSTED_PROXY entry %q is an IPv4-mapped prefix shorter than /96; write the IPv4 CIDR instead", part)
				}
				p = netip.PrefixFrom(p.Addr().Unmap(), p.Bits()-96)
			}
			out = append(out, p.Masked())
			continue
		}
		a, err := netip.ParseAddr(part)
		if err != nil {
			return nil, fmt.Errorf("EG_SYNC_TRUSTED_PROXY has a bad entry %q (want CIDR like 172.18.0.0/16)", part)
		}
		a = a.Unmap()
		out = append(out, netip.PrefixFrom(a, a.BitLen()))
	}
	return out, nil
}

// FromEnv is Load with the real environment.
func FromEnv() (Config, error) { return Load(os.Getenv) }
