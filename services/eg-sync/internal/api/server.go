// Package api is eg-sync's HTTP layer (architecture.md §5.2).
//
// Purpose: build the router (stdlib net/http, Go 1.22 method patterns), the
// shared middleware (panic guard, JSON access log without bodies or tokens,
// 5 s handler deadline per rule G1, per-IP rate limit on auth routes), the
// JSON helpers and the hardened *http.Server (rule R7 timeouts).
package api

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"net/netip"
	"strings"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// Limits shared by every handler.
const (
	handlerTimeout = 5 * time.Second // rule G1
	maxJSONBody    = 64 << 10        // auth bodies are small; refuse anything bigger early
)

// Server holds the dependencies the handlers share.
type Server struct {
	Store          *store.Store
	Hasher         *auth.Hasher
	Tokens         *auth.Tokens
	PreloginSecret []byte
	Log            *slog.Logger
	Version        string
	// Now is the clock; tests move it to step through backoff and expiry.
	Now func() time.Time
	// AuthRatePerMin caps requests per IP per minute on /v1/auth/*, on top of
	// the per-email backoff. Zero means the default.
	AuthRatePerMin int
	// TrustedProxies (EG_SYNC_TRUSTED_PROXY) may set the client IP through
	// X-Forwarded-For; see clientAddr.
	TrustedProxies []netip.Prefix
	// HandlerTimeout is the per-request deadline (rule G1). Zero means
	// handlerTimeout; tests shorten it to reach the busy path quickly.
	HandlerTimeout time.Duration

	limiter   *ipLimiter
	objectSem chan struct{} // objectSlots; see acquireObjectSlot
}

// New fills defaults and returns a ready Server.
func New(s Server) *Server {
	if s.Now == nil {
		s.Now = time.Now
	}
	if s.Log == nil {
		s.Log = slog.New(slog.NewJSONHandler(io.Discard, nil))
	}
	if s.Version == "" {
		s.Version = "dev"
	}
	if s.HandlerTimeout <= 0 {
		s.HandlerTimeout = handlerTimeout
	}
	if s.AuthRatePerMin <= 0 {
		s.AuthRatePerMin = 60
	}
	s.limiter = newIPLimiter(s.AuthRatePerMin, s.Now)
	s.objectSem = make(chan struct{}, objectSlots)
	return &s
}

// Handler returns the full router wrapped in middleware.
func (s *Server) Handler() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /health", s.handleHealth)

	authRoutes := map[string]http.HandlerFunc{
		"POST /v1/auth/register": s.handleRegister,
		"POST /v1/auth/prelogin": s.handlePrelogin,
		"POST /v1/auth/login":    s.handleLogin,
		"POST /v1/auth/refresh":  s.handleRefresh,
		"POST /v1/auth/rewrap":   s.requireAccess(s.handleRewrap),
		"POST /v1/auth/recover":  s.handleRecover,
	}
	for pattern, h := range authRoutes {
		mux.Handle(pattern, s.rateLimit(h))
	}

	// Sync traffic (many object reads and writes per minute) is not put
	// under the auth limiter; the access token and DeviceActive guard it.
	accessRoutes := map[string]http.HandlerFunc{
		"GET /v1/vaults":                     s.handleListVaults,
		"POST /v1/vaults":                    s.handleCreateVault,
		"GET /v1/vaults/{uuid}/objects/{id}": s.handleGetObject,
		"PUT /v1/vaults/{uuid}/objects/{id}": s.handlePutObject,
		"POST /v1/vaults/{uuid}/collect":     s.handleCollect,
		"GET /v1/devices":                    s.handleListDevices,
		"DELETE /v1/devices/{id}":            s.handleRevokeDevice,
	}
	for pattern, h := range accessRoutes {
		mux.Handle(pattern, s.requireAccess(h))
	}
	// Account deletion runs Argon2, so it gets the auth limiter too.
	mux.Handle("DELETE /v1/account", s.rateLimit(s.requireAccess(s.handleDeleteAccount)))
	return s.recoverPanic(s.accessLog(s.deadline(jsonMuxErrors(mux))))
}

// jsonMuxErrors keeps the mux's own 404 and 405 answers (with Allow) but
// sends them as JSON like every other error. A catch-all "/" route can't do
// this: it would also swallow the 405s.
func jsonMuxErrors(mux *http.ServeMux) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h, pattern := mux.Handler(r)
		if rt, ok := r.Context().Value(routeKey).(*string); ok {
			*rt = pattern // for the access log; "" = no route matched
		}
		if pattern != "" {
			// mux.ServeHTTP, not h: only the mux fills r.PathValue.
			mux.ServeHTTP(w, r)
			return
		}
		rec := &captureWriter{header: http.Header{}, status: http.StatusNotFound}
		h.ServeHTTP(rec, r)
		if allow := rec.header.Get("Allow"); allow != "" {
			w.Header().Set("Allow", allow)
		}
		writeError(w, rec.status, strings.ToLower(http.StatusText(rec.status)))
	})
}

// captureWriter records the status the mux's error handler picks and drops
// its plain-text body.
type captureWriter struct {
	header http.Header
	status int
}

func (c *captureWriter) Header() http.Header         { return c.header }
func (c *captureWriter) Write(b []byte) (int, error) { return len(b), nil }
func (c *captureWriter) WriteHeader(code int)        { c.status = code }

// NewHTTPServer wraps h with the R7 timeouts, so a slow or stalled client
// can't hold a connection (or a goroutine) open forever.
func NewHTTPServer(addr string, h http.Handler, log *slog.Logger) *http.Server {
	return &http.Server{
		Addr:              addr,
		Handler:           h,
		ReadHeaderTimeout: 5 * time.Second,
		ReadTimeout:       30 * time.Second,
		WriteTimeout:      30 * time.Second,
		IdleTimeout:       120 * time.Second,
		MaxHeaderBytes:    16 << 10,
		ErrorLog:          slog.NewLogLogger(log.Handler(), slog.LevelWarn),
	}
}

// handleHealth answers {status, version}; "degraded" + 503 if the DB is down,
// so the edge can stop sending traffic.
func (s *Server) handleHealth(w http.ResponseWriter, r *http.Request) {
	if err := s.Store.Ping(r.Context()); err != nil {
		s.Log.Error("health: db ping failed", "err", err)
		writeJSON(w, http.StatusServiceUnavailable, map[string]string{"status": "degraded", "version": s.Version})
		return
	}
	writeJSON(w, http.StatusOK, map[string]string{"status": "ok", "version": s.Version})
}

// ---- middleware ----

// recoverPanic turns a handler panic into a 500 instead of a dropped
// connection, and logs it without the request body. http.ErrAbortHandler is
// re-raised: it is net/http's own "drop this connection" signal. If the
// handler already sent headers, a second status line can't be sent, so it
// only logs.
func (s *Server) recoverPanic(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		sw := &statusWriter{ResponseWriter: w, status: http.StatusOK}
		defer func() {
			v := recover()
			if v == nil {
				return
			}
			if v == http.ErrAbortHandler {
				panic(v)
			}
			s.Log.Error("panic", "method", r.Method, "panic", fmt.Sprint(v))
			if !sw.wrote {
				writeError(sw, http.StatusInternalServerError, "internal error")
			}
		}()
		next.ServeHTTP(sw, r)
	})
}

// statusWriter remembers the status and whether anything was sent yet.
type statusWriter struct {
	http.ResponseWriter
	status int
	wrote  bool
}

func (w *statusWriter) WriteHeader(code int) {
	if !w.wrote {
		w.status, w.wrote = code, true
	}
	w.ResponseWriter.WriteHeader(code)
}

func (w *statusWriter) Write(b []byte) (int, error) {
	w.wrote = true
	return w.ResponseWriter.Write(b)
}

// accessLog writes one JSON line per request: method, the matched route
// pattern (e.g. "PUT /v1/vaults/{uuid}/objects/{id}", never the real path,
// which holds vault uuids, object digests and device ids), status and time.
// Never headers (tokens), bodies (keys) or query strings, per rule R5.
func (s *Server) accessLog(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now() // wall clock, not s.Now: tests freeze s.Now
		sw, ok := w.(*statusWriter)
		if !ok {
			sw = &statusWriter{ResponseWriter: w, status: http.StatusOK}
		}
		route := new(string)
		next.ServeHTTP(sw, r.WithContext(context.WithValue(r.Context(), routeKey, route)))
		if *route == "" {
			*route = "unmatched"
		}
		s.Log.Info("request", "method", r.Method, "route", *route, "status", sw.status,
			"ms", time.Since(start).Milliseconds())
	})
}

// deadline gives each request a 5 s context (rule G1); DB calls and the
// hashing queue honour it.
func (s *Server) deadline(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		ctx, cancel := context.WithTimeout(r.Context(), s.HandlerTimeout)
		defer cancel()
		next.ServeHTTP(w, r.WithContext(ctx))
	})
}

// rateLimit applies the per-IP cap to an auth route (rule G4).
func (s *Server) rateLimit(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if wait, ok := s.limiter.allow(s.clientKey(r)); !ok {
			tooMany(w, wait)
			return
		}
		next.ServeHTTP(w, r)
	})
}

type ctxKey int

const (
	claimsKey ctxKey = 1
	routeKey  ctxKey = 2 // *string the mux wrapper fills for accessLog
)

// requireAccess checks the Bearer access token and that its device is still
// live, then passes the claims on in the context.
func (s *Server) requireAccess(next http.HandlerFunc) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		h := r.Header.Get("Authorization")
		tok, found := strings.CutPrefix(h, "Bearer ")
		if !found {
			writeError(w, http.StatusUnauthorized, "unauthorized")
			return
		}
		c, err := s.Tokens.ParseAccess(strings.TrimSpace(tok), s.Now())
		if err != nil {
			writeError(w, http.StatusUnauthorized, "unauthorized")
			return
		}
		ok, err := s.Store.DeviceActive(r.Context(), c.Did, c.Sub)
		if err != nil {
			s.Log.Error("auth: device check failed", "err", err)
			s.internalError(w, r, err)
			return
		}
		if !ok {
			writeError(w, http.StatusUnauthorized, "unauthorized")
			return
		}
		next(w, r.WithContext(context.WithValue(r.Context(), claimsKey, c)))
	}
}

func claimsFrom(r *http.Request) auth.Claims {
	c, _ := r.Context().Value(claimsKey).(auth.Claims)
	return c
}

// ---- JSON helpers ----

// decodeJSON reads one JSON object of at most maxJSONBody bytes into dst,
// rejecting unknown fields and trailing data, so a typo in a client field
// name fails loudly instead of silently storing nothing. The whole body is
// read first, so the size cap holds however the bytes are spread (a small
// object plus 70 KiB of spaces is still 413).
func decodeJSON(w http.ResponseWriter, r *http.Request, dst any) bool {
	body, err := io.ReadAll(http.MaxBytesReader(w, r.Body, maxJSONBody))
	if err != nil {
		var tooBig *http.MaxBytesError
		if errors.As(err, &tooBig) {
			writeError(w, http.StatusRequestEntityTooLarge, "body too large")
			return false
		}
		writeError(w, http.StatusBadRequest, "bad body")
		return false
	}
	dec := json.NewDecoder(bytes.NewReader(body))
	dec.DisallowUnknownFields()
	if err := dec.Decode(dst); err != nil {
		writeError(w, http.StatusBadRequest, "bad json")
		return false
	}
	// Anything but whitespace after the object is an error.
	if _, err := dec.Token(); err != io.EOF {
		writeError(w, http.StatusBadRequest, "bad json")
		return false
	}
	return true
}

// internalError answers a failed store or crypto call. When the server is
// only overloaded (the request deadline passed, or SQLite stayed busy,
// locked or was interrupted by the deadline) it is 503 with Retry-After, so
// clients back off and retry; anything else is 500. A 5xx after a backoff
// booking releases it either way (see reserve).
func (s *Server) internalError(w http.ResponseWriter, r *http.Request, err error) {
	if r.Context().Err() != nil || errors.Is(err, context.DeadlineExceeded) || sqliteBusy(err) {
		w.Header().Set("Retry-After", "1")
		writeError(w, http.StatusServiceUnavailable, "busy")
		return
	}
	writeError(w, http.StatusInternalServerError, "internal error")
}

// sqliteBusy reports SQLITE_BUSY (5), SQLITE_LOCKED (6) or SQLITE_INTERRUPT
// (9) from the driver, by its Code method, so this package needs no import
// of the driver.
func sqliteBusy(err error) bool {
	var c interface{ Code() int }
	if !errors.As(err, &c) {
		return false
	}
	switch c.Code() & 0xff {
	case 5, 6, 9:
		return true
	}
	return false
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("X-Content-Type-Options", "nosniff")
	w.Header().Set("Cache-Control", "no-store") // responses carry tokens and wrapped keys
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v) // the client went away; nothing useful to do
}

func writeError(w http.ResponseWriter, status int, msg string) {
	writeJSON(w, status, map[string]string{"error": msg})
}

// tooMany writes 429 with Retry-After in whole seconds (at least 1).
func tooMany(w http.ResponseWriter, wait time.Duration) {
	secs := int64((wait + time.Second - 1) / time.Second)
	if secs < 1 {
		secs = 1
	}
	w.Header().Set("Retry-After", fmt.Sprint(secs))
	writeError(w, http.StatusTooManyRequests, "too many requests")
}
