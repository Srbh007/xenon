// Purpose: the key routes of architecture.md §5.2 / §4.2 crypto steps 4–5.
// rewrap: a passphrase change on a logged-in device (access token AND the
// current login_key, rule G4). recover: a lost passphrase, proved with the
// recovery key. Both only swap the login hash and the client's new salt,
// params and wrapped kek; no data is re-encrypted and the server never sees
// the kek (rule G3).
package api

import (
	"encoding/json"
	"errors"
	"net/http"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// newKeysReq is the part rewrap and recover share.
type newKeysReq struct {
	NewLoginKey       []byte          `json:"new_login_key"`
	NewKDFSalt        []byte          `json:"new_kdf_salt"`
	NewKDFParams      json.RawMessage `json:"new_kdf_params"`
	NewWrappedDataKey []byte          `json:"new_wrapped_data_key"`
}

// valid checks the new values and returns the compact params.
func (n newKeysReq) valid() (string, bool) {
	params, ok := compactParams(n.NewKDFParams)
	return params, ok && validLoginKey(n.NewLoginKey) && len(n.NewKDFSalt) == auth.KDFSaltLen && validWrapped(n.NewWrappedDataKey)
}

type rewrapReq struct {
	LoginKey []byte `json:"login_key"`
	newKeysReq
}

// handleRewrap changes the passphrase. Why the login_key on top of the
// access token: a stolen 15-minute token alone must not be enough to lock
// the owner out of their own data. Other devices' token families are
// revoked, since a passphrase change often means a device was lost.
func (s *Server) handleRewrap(w http.ResponseWriter, r *http.Request) {
	c := claimsFrom(r)
	var req rewrapReq
	if !decodeJSON(w, r, &req) {
		return
	}
	params, ok := req.valid()
	if !ok || !validLoginKey(req.LoginKey) {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	key := auth.AttemptKey(s.PreloginSecret, scopeRewrap, s.clientKey(r), c.Sub)
	release, reserved := s.reserve(w, r, key, auth.LoginBackoff)
	if !reserved {
		return
	}
	defer release()
	a, err := s.Store.AccountByID(r.Context(), c.Sub)
	found := err == nil
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		s.Log.Error("rewrap: lookup failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	ok, err = s.Hasher.Verify(r.Context(), a.AuthHash, found, req.LoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	if !ok {
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	}
	s.replaceKeys(w, r, key, a.ID, req.newKeysReq, params, c.Did)
}

type recoverReq struct {
	Email            string `json:"email"`
	RecoveryLoginKey []byte `json:"recovery_login_key"`
	newKeysReq
}

// handleRecover sets a new passphrase with the recovery key and revokes
// every token family: whoever had the old passphrase is logged out.
// Limited to 3 tries per hour per IP + email (RecoverLimit).
func (s *Server) handleRecover(w http.ResponseWriter, r *http.Request) {
	var req recoverReq
	if !decodeJSON(w, r, &req) {
		return
	}
	email := auth.NormalizeEmail(req.Email)
	params, ok := req.valid()
	if !ok || !auth.ValidEmail(email) || !validLoginKey(req.RecoveryLoginKey) {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	key := auth.AttemptKey(s.PreloginSecret, scopeRecover, s.clientKey(r), email)
	release, reserved := s.reserve(w, r, key, auth.RecoverLimit)
	if !reserved {
		return
	}
	defer release()
	a, err := s.Store.AccountByEmail(r.Context(), email)
	found := err == nil
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		s.Log.Error("recover: lookup failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	// Dummy verify for an unknown email, like login.
	ok, err = s.Hasher.Verify(r.Context(), a.RecoveryAuthHash, found, req.RecoveryLoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	if !ok {
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	}
	s.replaceKeys(w, r, key, a.ID, req.newKeysReq, params, "")
}

// replaceKeys hashes the new login key, stores the new wrapped values and
// revokes tokens (all but keepDevice's), then answers 204.
func (s *Server) replaceKeys(w http.ResponseWriter, r *http.Request, key, accountID string, n newKeysReq, params, keepDevice string) {
	h, err := s.Hasher.Hash(r.Context(), n.NewLoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	err = s.Store.ReplaceKeys(r.Context(), accountID,
		store.NewKeys{AuthHash: h, KDFSalt: n.NewKDFSalt, KDFParams: params, WrappedDataKey: n.NewWrappedDataKey},
		keepDevice, s.Now().Unix())
	if errors.Is(err, store.ErrNotFound) {
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	}
	if err != nil {
		s.Log.Error("replace keys failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	s.clear(r, key)
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(http.StatusNoContent)
}
