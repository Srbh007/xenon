// Purpose: the account routes of architecture.md §5.2: register (invite bound
// to the email), prelogin (real or HMAC-fake salt), login (Argon2 verify with
// a dummy run for unknown emails, backoff from login_attempts) and refresh
// (rotation; reuse revokes the family). Only hashes and the client's wrapped
// keys are stored; the passphrase never reaches the server (P4W1-D3).
package api

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"net/http"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// Field limits. Keys are 32 bytes in practice; the slack allows a future KDF
// change without letting a client store megabytes per account.
const (
	minLoginKey   = 16
	maxLoginKey   = 128
	maxWrappedKey = 1024
	maxKDFParams  = 1024
	maxInvite     = 128
	maxDeviceName = 64
	maxPlatform   = 32
)

// Messages are fixed strings so an unknown email and a wrong key get the
// exact same 401 body.
const (
	msgBadLogin  = "invalid email or key"
	msgBadInvite = "invalid invite"
	msgBadToken  = "invalid token"
)

// attempt scopes keep each route's backoff bucket separate.
const (
	scopeLogin    = "login"
	scopeRegister = "register"
	scopeRefresh  = "refresh"
	scopeRewrap   = "rewrap"
	scopeRecover  = "recover"
)

// validLoginKey checks a login-key-like secret's length.
func validLoginKey(k []byte) bool { return len(k) >= minLoginKey && len(k) <= maxLoginKey }

func validWrapped(k []byte) bool { return len(k) > 0 && len(k) <= maxWrappedKey }

// compactParams checks kdf_params is a small JSON object and returns it in
// compact form for the TEXT column. The server never interprets it; it only
// hands it back at prelogin.
func compactParams(raw json.RawMessage) (string, bool) {
	if len(raw) == 0 || len(raw) > maxKDFParams {
		return "", false
	}
	// Must be an object: null, arrays and scalars are refused (null would
	// unmarshal into a nil map without an error, hence the nil check).
	var obj map[string]any
	if err := json.Unmarshal(raw, &obj); err != nil || obj == nil {
		return "", false
	}
	var buf bytes.Buffer
	if err := json.Compact(&buf, raw); err != nil {
		return "", false
	}
	return buf.String(), true
}

// reserve is the backoff gate. In one IMMEDIATE transaction it either
// answers 429 (key still waiting) or books this attempt as a failure in
// advance under policy, before any Argon2 runs. Why book first: with a
// separate check and record, a burst of parallel guesses would all pass the
// check before the first failure was written. A success calls clear.
//
// The returned func must be deferred: if the handler ends with a 5xx (503
// busy hasher, a DB error), no guess was checked, so the booking is
// released and an overloaded server doesn't push honest users into backoff
// (W1 handoff item 1).
func (s *Server) reserve(w http.ResponseWriter, r *http.Request, key string, policy func(int) (time.Duration, int)) (func(), bool) {
	b, wait, ok, err := s.Store.ReserveAttemptBooked(r.Context(), key, s.Now().Unix(), policy)
	if err != nil {
		s.Log.Error("backoff: reserve failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return func() {}, false
	}
	if !ok {
		tooMany(w, wait)
		return func() {}, false
	}
	return func() {
		sw, isSW := w.(*statusWriter)
		if !isSW || sw.status < 500 {
			return
		}
		// The request context may be the reason for the 5xx (deadline), so
		// the release gets its own short one.
		ctx, cancel := context.WithTimeout(context.WithoutCancel(r.Context()), 2*time.Second)
		defer cancel()
		if err := s.Store.ReleaseAttempt(ctx, b); err != nil {
			s.Log.Error("backoff: release failed", "err", err)
		}
	}, true
}

// clear forgets key's failures after a success.
func (s *Server) clear(r *http.Request, key string) {
	if err := s.Store.ClearAttempts(r.Context(), key); err != nil {
		s.Log.Error("backoff: clear failed", "err", err)
	}
}

// hashErr maps a hashing failure: a full queue until the deadline is 503,
// anything else 500.
func (s *Server) hashErr(w http.ResponseWriter, err error) {
	if errors.Is(err, auth.ErrBusy) {
		w.Header().Set("Retry-After", "1")
		writeError(w, http.StatusServiceUnavailable, "busy")
		return
	}
	s.Log.Error("hash failed", "err", err)
	writeError(w, http.StatusInternalServerError, "internal error")
}

type registerReq struct {
	Email                  string          `json:"email"`
	Invite                 string          `json:"invite"`
	LoginKey               []byte          `json:"login_key"`
	KDFSalt                []byte          `json:"kdf_salt"`
	KDFParams              json.RawMessage `json:"kdf_params"`
	WrappedDataKey         []byte          `json:"wrapped_data_key"`
	RecoveryLoginKey       []byte          `json:"recovery_login_key"`
	RecoveryWrappedDataKey []byte          `json:"recovery_wrapped_data_key"`
}

// handleRegister creates an account from an invite bound to the same email.
func (s *Server) handleRegister(w http.ResponseWriter, r *http.Request) {
	var req registerReq
	if !decodeJSON(w, r, &req) {
		return
	}
	email := auth.NormalizeEmail(req.Email)
	params, paramsOK := compactParams(req.KDFParams)
	if !auth.ValidEmail(email) || req.Invite == "" || len(req.Invite) > maxInvite ||
		!validLoginKey(req.LoginKey) || !validLoginKey(req.RecoveryLoginKey) ||
		len(req.KDFSalt) != auth.KDFSaltLen || !paramsOK ||
		!validWrapped(req.WrappedDataKey) || !validWrapped(req.RecoveryWrappedDataKey) {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	key := auth.AttemptKey(s.PreloginSecret, scopeRegister, s.clientKey(r), email)
	release, reserved := s.reserve(w, r, key, auth.LoginBackoff)
	if !reserved {
		return
	}
	defer release()
	inviteHash := auth.HashInvite(req.Invite)
	now := s.Now().Unix()
	ok, err := s.Store.InviteUsable(r.Context(), inviteHash, email, now)
	if err != nil {
		s.Log.Error("register: invite check failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	if !ok {
		writeError(w, http.StatusForbidden, msgBadInvite)
		return
	}
	authHash, err := s.Hasher.Hash(r.Context(), req.LoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	recHash, err := s.Hasher.Hash(r.Context(), req.RecoveryLoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	id, err := auth.NewID()
	if err != nil {
		s.Log.Error("register: id failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	acct := store.Account{ID: id, Email: email, AuthHash: authHash, KDFSalt: req.KDFSalt, KDFParams: params,
		WrappedDataKey: req.WrappedDataKey, RecoveryAuthHash: recHash, RecoveryWrappedDataKey: req.RecoveryWrappedDataKey}
	err = s.Store.Register(r.Context(), inviteHash, acct, now)
	switch {
	case errors.Is(err, store.ErrBadInvite), errors.Is(err, store.ErrEmailTaken):
		// Same 403 for both: the invite can't be used either way.
		writeError(w, http.StatusForbidden, msgBadInvite)
		return
	case err != nil:
		s.Log.Error("register: store failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	s.clear(r, key)
	writeJSON(w, http.StatusOK, map[string]string{"account_id": id})
}

type preloginReq struct {
	Email string `json:"email"`
}

type preloginResp struct {
	KDFSalt   []byte          `json:"kdf_salt"`
	KDFParams json.RawMessage `json:"kdf_params"`
}

// handlePrelogin returns the account's KDF salt and params. For an unknown
// email it returns HMAC(prelogin secret, email) with the default params, so
// the answer is stable and looks real: prelogin can't be used to test
// which emails have accounts.
func (s *Server) handlePrelogin(w http.ResponseWriter, r *http.Request) {
	var req preloginReq
	if !decodeJSON(w, r, &req) {
		return
	}
	email := auth.NormalizeEmail(req.Email)
	if !auth.ValidEmail(email) {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	// Computed every time so both paths do the same work.
	resp := preloginResp{KDFSalt: auth.PreloginSalt(s.PreloginSecret, email), KDFParams: json.RawMessage(auth.DefaultKDFParams)}
	a, err := s.Store.AccountByEmail(r.Context(), email)
	switch {
	case err == nil:
		resp = preloginResp{KDFSalt: a.KDFSalt, KDFParams: json.RawMessage(a.KDFParams)}
	case !errors.Is(err, store.ErrNotFound):
		s.Log.Error("prelogin: lookup failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	writeJSON(w, http.StatusOK, resp)
}

type loginReq struct {
	Email      string `json:"email"`
	LoginKey   []byte `json:"login_key"`
	DeviceName string `json:"device_name"`
	Platform   string `json:"platform"`
}

type loginResp struct {
	AccessToken    string `json:"access_token"`
	RefreshToken   string `json:"refresh_token"`
	DeviceID       string `json:"device_id"`
	WrappedDataKey []byte `json:"wrapped_data_key"`
}

// handleLogin verifies the login key and opens a device session.
func (s *Server) handleLogin(w http.ResponseWriter, r *http.Request) {
	var req loginReq
	if !decodeJSON(w, r, &req) {
		return
	}
	email := auth.NormalizeEmail(req.Email)
	if !auth.ValidEmail(email) || !validLoginKey(req.LoginKey) ||
		req.DeviceName == "" || len(req.DeviceName) > maxDeviceName || req.Platform == "" || len(req.Platform) > maxPlatform {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	key := auth.AttemptKey(s.PreloginSecret, scopeLogin, s.clientKey(r), email)
	release, reserved := s.reserve(w, r, key, auth.LoginBackoff)
	if !reserved {
		return
	}
	defer release()
	a, err := s.Store.AccountByEmail(r.Context(), email)
	found := err == nil
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		s.Log.Error("login: lookup failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	// One Argon2 run on both paths (dummy hash when !found).
	ok, err := s.Hasher.Verify(r.Context(), a.AuthHash, found, req.LoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	if !ok {
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	}
	s.clear(r, key)

	deviceID, err := auth.NewID()
	if err != nil {
		s.Log.Error("login: id failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	familyID, err := auth.NewID()
	if err != nil {
		s.Log.Error("login: id failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	refresh, rid, rhash, err := auth.NewRefresh()
	if err != nil {
		s.Log.Error("login: refresh failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	now := s.Now()
	err = s.Store.CreateDeviceSession(r.Context(),
		store.Device{ID: deviceID, AccountID: a.ID, Name: req.DeviceName, Platform: req.Platform},
		store.RefreshToken{ID: rid, DeviceID: deviceID, FamilyID: familyID, TokenHash: rhash, ExpiresAt: now.Add(auth.RefreshTTL).Unix()},
		now.Unix())
	if err != nil {
		s.Log.Error("login: session failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	access, err := s.Tokens.IssueAccess(a.ID, deviceID, now)
	if err != nil {
		s.Log.Error("login: access failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	writeJSON(w, http.StatusOK, loginResp{AccessToken: access, RefreshToken: refresh, DeviceID: deviceID, WrappedDataKey: a.WrappedDataKey})
}

type refreshReq struct {
	RefreshToken string `json:"refresh_token"`
}

type tokenPair struct {
	AccessToken  string `json:"access_token"`
	RefreshToken string `json:"refresh_token"`
}

// handleRefresh swaps a refresh token for a new pair. A replayed (already
// spent) token revokes its whole family, logging the device out everywhere
// that family reached, because it means the token leaked.
func (s *Server) handleRefresh(w http.ResponseWriter, r *http.Request) {
	var req refreshReq
	if !decodeJSON(w, r, &req) {
		return
	}
	// Bucket per IP + token id: a client with one broken token slows only
	// itself, not everyone behind the same address. Secrets are 256-bit, so
	// the per-IP limiter is enough against guessing.
	id, hash, ok := auth.ParseRefresh(req.RefreshToken)
	key := auth.AttemptKey(s.PreloginSecret, scopeRefresh, s.clientKey(r), id)
	release, reserved := s.reserve(w, r, key, auth.LoginBackoff)
	if !reserved {
		return
	}
	defer release()
	if !ok {
		writeError(w, http.StatusUnauthorized, msgBadToken)
		return
	}
	next, nid, nhash, err := auth.NewRefresh()
	if err != nil {
		s.Log.Error("refresh: new token failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	now := s.Now()
	accountID, deviceID, err := s.Store.RotateRefresh(r.Context(), id, hash,
		store.RefreshToken{ID: nid, TokenHash: nhash, ExpiresAt: now.Add(auth.RefreshTTL).Unix()}, now.Unix())
	switch {
	case errors.Is(err, store.ErrTokenReuse):
		s.Log.Warn("refresh: token reuse, family revoked")
		writeError(w, http.StatusUnauthorized, msgBadToken)
		return
	case errors.Is(err, store.ErrBadToken):
		writeError(w, http.StatusUnauthorized, msgBadToken)
		return
	case err != nil:
		s.Log.Error("refresh: rotate failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	s.clear(r, key)
	access, err := s.Tokens.IssueAccess(accountID, deviceID, now)
	if err != nil {
		s.Log.Error("refresh: access failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	writeJSON(w, http.StatusOK, tokenPair{AccessToken: access, RefreshToken: next})
}
