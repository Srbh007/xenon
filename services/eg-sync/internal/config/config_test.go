// Purpose: config fails fast on missing or weak secrets and never prints them.
package config

import (
	"strings"
	"testing"
)

func TestLoad(t *testing.T) {
	jwt := strings.Repeat("j", 64)
	pre := strings.Repeat("p", 32)
	tests := []struct {
		name    string
		env     map[string]string
		wantErr string
	}{
		{"ok with defaults", map[string]string{"EG_SYNC_JWT_SECRET": jwt, "EG_SYNC_PRELOGIN_SECRET": pre}, ""},
		{"missing jwt", map[string]string{"EG_SYNC_PRELOGIN_SECRET": pre}, "EG_SYNC_JWT_SECRET is not set"},
		{"short jwt", map[string]string{"EG_SYNC_JWT_SECRET": "short", "EG_SYNC_PRELOGIN_SECRET": pre}, "EG_SYNC_JWT_SECRET is shorter"},
		{"missing prelogin", map[string]string{"EG_SYNC_JWT_SECRET": jwt}, "EG_SYNC_PRELOGIN_SECRET is not set"},
		{"same secret twice", map[string]string{"EG_SYNC_JWT_SECRET": jwt, "EG_SYNC_PRELOGIN_SECRET": jwt}, "must differ"},
		{"bad proxy", map[string]string{"EG_SYNC_JWT_SECRET": jwt, "EG_SYNC_PRELOGIN_SECRET": pre, "EG_SYNC_TRUSTED_PROXY": "10.0.0.0/8, nope"}, "EG_SYNC_TRUSTED_PROXY"},
		{"bad port", map[string]string{"EG_SYNC_JWT_SECRET": jwt, "EG_SYNC_PRELOGIN_SECRET": pre, "EG_SYNC_PORT": "99999"}, "EG_SYNC_PORT"},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			c, err := Load(func(k string) string { return tc.env[k] })
			if tc.wantErr == "" {
				if err != nil {
					t.Fatal(err)
				}
				if c.Port != 8081 || c.DBPath == "" {
					t.Fatalf("defaults not applied: %v", c)
				}
				if s := c.String(); strings.Contains(s, jwt) || strings.Contains(s, pre) {
					t.Fatalf("String() leaks a secret: %s", s)
				}
				return
			}
			if err == nil || !strings.Contains(err.Error(), tc.wantErr) {
				t.Fatalf("err = %v, want %q", err, tc.wantErr)
			}
			if strings.Contains(err.Error(), jwt) || strings.Contains(err.Error(), pre) {
				t.Fatalf("error leaks a secret: %v", err)
			}
		})
	}
}

func TestParseProxies(t *testing.T) {
	tests := []struct {
		in   string
		want []string
	}{
		{"", nil},
		{"172.18.0.0/16", []string{"172.18.0.0/16"}},
		{" 10.0.0.1 , 2001:db8::/32,", []string{"10.0.0.1/32", "2001:db8::/32"}},
		{"10.1.2.3/8", []string{"10.0.0.0/8"}},
	}
	for _, tc := range tests {
		got, err := ParseProxies(tc.in)
		if err != nil {
			t.Fatalf("%q: %v", tc.in, err)
		}
		if len(got) != len(tc.want) {
			t.Fatalf("%q: got %v, want %v", tc.in, got, tc.want)
		}
		for i := range got {
			if got[i].String() != tc.want[i] {
				t.Fatalf("%q: got %v, want %v", tc.in, got, tc.want)
			}
		}
	}
}
