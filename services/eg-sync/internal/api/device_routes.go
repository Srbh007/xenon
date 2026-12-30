// Purpose: device and account routes of architecture.md §5.2. List the
// account's devices (the caller's own marked current), revoke one (its
// refresh tokens die in the same transaction and its access tokens fail the
// next DeviceActive check), and delete the account, which needs the
// login_key again on top of the access token (a stolen 15-minute token
// alone must not be able to erase someone's data). Deletion marks the
// account; the maintenance job purges it after 24 h.
package api

import (
	"errors"
	"net/http"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

const scopeDelete = "delete"

type deviceJSON struct {
	ID       string `json:"id"`
	Name     string `json:"name"`
	Platform string `json:"platform"`
	LastSeen int64  `json:"last_seen"`
	Current  bool   `json:"current"`
}

// handleListDevices answers the account's live devices.
func (s *Server) handleListDevices(w http.ResponseWriter, r *http.Request) {
	c := claimsFrom(r)
	ds, err := s.Store.ListDevices(r.Context(), c.Sub)
	if err != nil {
		s.Log.Error("devices: list failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	out := make([]deviceJSON, 0, len(ds))
	for _, d := range ds {
		out = append(out, deviceJSON{ID: d.ID, Name: d.Name, Platform: d.Platform, LastSeen: d.LastSeen, Current: d.ID == c.Did})
	}
	writeJSON(w, http.StatusOK, out)
}

// handleRevokeDevice revokes one of the account's devices (the caller's own
// too: that is "sign out here"). 404 for an id that isn't a live device of
// this account.
func (s *Server) handleRevokeDevice(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	if len(id) != 36 {
		writeError(w, http.StatusNotFound, "not found")
		return
	}
	err := s.Store.RevokeDevice(r.Context(), claimsFrom(r).Sub, id, s.Now().Unix())
	switch {
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusNotFound, "not found")
		return
	case err != nil:
		s.Log.Error("devices: revoke failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(http.StatusNoContent)
}

type deleteAccountReq struct {
	LoginKey []byte `json:"login_key"`
}

// handleDeleteAccount verifies the login key (with the same per-IP +
// account backoff as rewrap) and marks the account deleted: every device
// and token is revoked at once; data is purged within 24 h and encrypted
// backups age out within 30 days.
func (s *Server) handleDeleteAccount(w http.ResponseWriter, r *http.Request) {
	c := claimsFrom(r)
	var req deleteAccountReq
	if !decodeJSON(w, r, &req) {
		return
	}
	if !validLoginKey(req.LoginKey) {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	key := auth.AttemptKey(s.PreloginSecret, scopeDelete, s.clientKey(r), c.Sub)
	release, reserved := s.reserve(w, r, key, auth.LoginBackoff)
	if !reserved {
		return
	}
	defer release()
	a, err := s.Store.AccountByID(r.Context(), c.Sub)
	found := err == nil
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		s.Log.Error("delete account: lookup failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	ok, err := s.Hasher.Verify(r.Context(), a.AuthHash, found, req.LoginKey)
	if err != nil {
		s.hashErr(w, err)
		return
	}
	if !ok {
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	}
	err = s.Store.MarkAccountDeleted(r.Context(), a.ID, s.Now().Unix())
	switch {
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusUnauthorized, msgBadLogin)
		return
	case err != nil:
		s.Log.Error("delete account: mark failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	s.clear(r, key)
	s.Log.Info("account marked deleted") // no id or email in the log
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(http.StatusNoContent)
}
