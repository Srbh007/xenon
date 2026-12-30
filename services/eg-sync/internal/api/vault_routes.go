// Purpose: the vault routes of architecture.md §5.2, shaped by what Helium's
// vault client expects (components/sync/engine/sync_vault/: opaque objects,
// ids ≤ 64 B, revisions ≤ 4096 B and non-empty, 16 MiB encrypted objects,
// "write if absent" or "write if revision matches", failed conditions as
// kConflict, collect never touching objects without an epoch).
//
//	GET  /v1/vaults                         list
//	POST /v1/vaults                         create (idempotent by uuid)
//	GET  /v1/vaults/{uuid}/objects/{id}     read, ?max_bytes=, ETag
//	PUT  /v1/vaults/{uuid}/objects/{id}     compare-and-set write
//	POST /v1/vaults/{uuid}/collect          raise the vault's min_epoch
//
// The server never reads object bytes; they are Helium's ciphertext.
package api

import (
	"crypto/rand"
	"encoding/base64"
	"errors"
	"fmt"
	"io"
	"math"
	"net/http"
	"strconv"
	"strings"
	"unicode"
	"unicode/utf8"

	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// Limits from Helium's sync_vault_limits.h and private_sync_provider_host.h.
const (
	maxObjectBytes = 16 << 20 // kSyncVaultMaximumEncryptedObjectBytes
	maxObjectID    = 64       // kSyncVaultMaximumObjectIdBytes
	maxRevision    = 4096     // kSyncVaultMaximumRevisionBytes
	maxVaultName   = 128      // kMaximumVaultNameBytes
	// Helium's webidl declares retentionEpoch and minimumRetainedEpoch as
	// "long" (int32), so nothing above 2^31-1 can come from a real client.
	maxRetentionVal = math.MaxInt32
	// objectSlots caps object bodies held in memory at once, so a burst of
	// uploads can't push the container past its memory limit. Worst case:
	// 3 slots x (16 MiB + 1 body + up to 16 MiB copied by the SQLite driver
	// on bind/scan) ≈ 100 MiB, under GOMEMLIMIT=180MiB with mem_limit 256m
	// (compose.eg.yml) leaving room for the page cache, Argon2 (4 x 19 MiB)
	// and the runtime. Extra requests wait for a slot until the deadline.
	objectSlots = 3
)

// validVaultUUID accepts a lowercase canonical UUID, the form Helium makes
// (base::Uuid::GenerateRandomV4().AsLowercaseString()) and checks
// (IsValidVaultUuid uses ParseLowercase).
func validVaultUUID(s string) bool {
	if len(s) != 36 {
		return false
	}
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch i {
		case 8, 13, 18, 23:
			if c != '-' {
				return false
			}
		default:
			if !(c >= '0' && c <= '9' || c >= 'a' && c <= 'f') {
				return false
			}
		}
	}
	return true
}

// validObjectID: 1-64 bytes. Helium's ids are fixed names ("head",
// "helium-vault-key-envelope-v1") or hex SHA-256 digests, so a strict
// URL-safe set loses nothing and keeps odd bytes out of paths and logs.
func validObjectID(s string) bool {
	if s == "" || len(s) > maxObjectID || s == "." || s == ".." {
		return false
	}
	for i := 0; i < len(s); i++ {
		c := s[i]
		if !(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '-' || c == '_' || c == '.') {
			return false
		}
	}
	return true
}

// validVaultName: 1-128 bytes of valid UTF-8 without control characters
// (Helium's listing rejects names it can't sanitize).
func validVaultName(s string) bool {
	if s == "" || len(s) > maxVaultName || !utf8.ValidString(s) {
		return false
	}
	for _, r := range s {
		if unicode.IsControl(r) {
			return false
		}
	}
	return true
}

// newRevision makes an opaque, unguessable revision: 128 random bits in
// base64url (22 chars), so it is safe inside a quoted ETag.
func newRevision() (string, error) {
	var b [16]byte
	if _, err := rand.Read(b[:]); err != nil {
		return "", fmt.Errorf("revision: %w", err)
	}
	return base64.RawURLEncoding.EncodeToString(b[:]), nil
}

// etag quotes a revision as an RFC 9110 strong entity tag.
func etag(rev string) string { return `"` + rev + `"` }

// parseIfMatch reads one entity tag, quoted (the ETag we sent) or bare (the
// revision from the JSON body). "*", lists and weak tags are refused: the
// browser only ever sends one exact revision.
func parseIfMatch(v string) (string, bool) {
	v = strings.TrimSpace(v)
	if len(v) >= 2 && v[0] == '"' && v[len(v)-1] == '"' {
		v = v[1 : len(v)-1]
	}
	if v == "" || len(v) > maxRevision || v == "*" || strings.HasPrefix(v, "W/") {
		return "", false
	}
	for i := 0; i < len(v); i++ {
		if c := v[i]; c <= ' ' || c > '~' || c == '"' || c == ',' {
			return "", false
		}
	}
	return v, true
}

// readObjectBody reads a PUT body into one []byte of at most
// maxObjectBytes+1 bytes (the extra byte proves "too big" without reading
// on). With a known Content-Length the slice is sized once to it (+1 to see
// EOF), so a 16 MiB upload costs 16 MiB, not the up to 2x a bytes.Buffer
// reaches while doubling; without one it grows by doubling but never past
// the cap.
func readObjectBody(body io.Reader, contentLength int64) (data []byte, tooBig bool, err error) {
	const limit = maxObjectBytes + 1
	size := 64 << 10
	if contentLength >= 0 && contentLength <= maxObjectBytes {
		size = int(contentLength) + 1
	}
	buf := make([]byte, 0, size)
	for {
		if len(buf) == cap(buf) {
			if cap(buf) >= limit {
				return nil, true, nil
			}
			nb := make([]byte, len(buf), min(max(2*cap(buf), 64<<10), limit))
			copy(nb, buf)
			buf = nb
		}
		n, rerr := body.Read(buf[len(buf):cap(buf)])
		buf = buf[:len(buf)+n]
		if rerr == io.EOF {
			break
		}
		if rerr != nil {
			return nil, false, rerr
		}
	}
	if len(buf) > maxObjectBytes {
		return nil, true, nil
	}
	return buf, false, nil
}

// acquireObjectSlot waits for one of the objectSlots, up to the request
// deadline; on timeout it answers 503 with Retry-After.
func (s *Server) acquireObjectSlot(w http.ResponseWriter, r *http.Request) (func(), bool) {
	select {
	case s.objectSem <- struct{}{}:
		return func() { <-s.objectSem }, true
	case <-r.Context().Done():
		w.Header().Set("Retry-After", "1")
		writeError(w, http.StatusServiceUnavailable, "busy")
		return nil, false
	}
}

type vaultJSON struct {
	UUID            string `json:"uuid"`
	Name            string `json:"name"`
	WrappedVaultKey []byte `json:"wrapped_vault_key"`
	CreatedAt       int64  `json:"created_at"`
}

func toVaultJSON(v store.Vault) vaultJSON {
	return vaultJSON{UUID: v.UUID, Name: v.Name, WrappedVaultKey: v.WrappedVaultKey, CreatedAt: v.CreatedAt}
}

// handleListVaults answers the account's vaults.
func (s *Server) handleListVaults(w http.ResponseWriter, r *http.Request) {
	vs, err := s.Store.ListVaults(r.Context(), claimsFrom(r).Sub)
	if err != nil {
		s.Log.Error("vaults: list failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	out := make([]vaultJSON, 0, len(vs))
	for _, v := range vs {
		out = append(out, toVaultJSON(v))
	}
	writeJSON(w, http.StatusOK, out)
}

type createVaultReq struct {
	UUID            string `json:"uuid"`
	Name            string `json:"name"`
	WrappedVaultKey []byte `json:"wrapped_vault_key"`
}

// handleCreateVault creates a vault: 201 when new, 200 with the stored row
// when the account already owns that uuid (Helium: "Creation is idempotent
// by vaultUuid"), 409 when another account owns it. wrapped_vault_key is
// optional: Helium keeps the vault key's envelope as an ordinary object
// ("helium-vault-key-envelope-v1") and sends only uuid and name.
func (s *Server) handleCreateVault(w http.ResponseWriter, r *http.Request) {
	var req createVaultReq
	if !decodeJSON(w, r, &req) {
		return
	}
	if !validVaultUUID(req.UUID) || !validVaultName(req.Name) || len(req.WrappedVaultKey) > maxWrappedKey {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	v, created, err := s.Store.CreateVault(r.Context(), claimsFrom(r).Sub,
		store.Vault{UUID: req.UUID, Name: req.Name, WrappedVaultKey: req.WrappedVaultKey}, s.Now().Unix())
	switch {
	case errors.Is(err, store.ErrVaultTaken):
		writeError(w, http.StatusConflict, "vault exists")
		return
	case errors.Is(err, store.ErrVaultLimit):
		writeError(w, http.StatusInsufficientStorage, "vault limit")
		return
	case err != nil:
		s.Log.Error("vaults: create failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	status := http.StatusOK
	if created {
		status = http.StatusCreated
	}
	writeJSON(w, status, toVaultJSON(v))
}

// objectPath reads and checks the {uuid} and {id} path values. A malformed
// one can't exist, so it is a 404 like a missing object.
func objectPath(w http.ResponseWriter, r *http.Request) (vault, id string, ok bool) {
	vault, id = r.PathValue("uuid"), r.PathValue("id")
	if !validVaultUUID(vault) || !validObjectID(id) {
		writeError(w, http.StatusNotFound, "not found")
		return "", "", false
	}
	return vault, id, true
}

// handleGetObject returns the object's bytes with ETag: "<revision>".
// max_bytes (optional, default and cap 16 MiB) is the most the reader will
// take; a bigger object is 413 and its data is never loaded.
func (s *Server) handleGetObject(w http.ResponseWriter, r *http.Request) {
	vault, id, ok := objectPath(w, r)
	if !ok {
		return
	}
	maxBytes := int64(maxObjectBytes)
	if v := r.URL.Query().Get("max_bytes"); v != "" {
		n, err := strconv.ParseInt(v, 10, 64)
		if err != nil || n < 0 {
			writeError(w, http.StatusBadRequest, "bad max_bytes")
			return
		}
		maxBytes = min(n, maxObjectBytes)
	}
	done, ok := s.acquireObjectSlot(w, r)
	if !ok {
		return
	}
	defer done()
	o, err := s.Store.GetObject(r.Context(), claimsFrom(r).Sub, vault, id, maxBytes)
	switch {
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusNotFound, "not found")
		return
	case errors.Is(err, store.ErrTooLarge):
		writeError(w, http.StatusRequestEntityTooLarge, "object larger than max_bytes")
		return
	case err != nil:
		s.Log.Error("objects: read failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	h := w.Header()
	h.Set("Content-Type", "application/octet-stream")
	h.Set("Content-Length", strconv.Itoa(len(o.Data)))
	h.Set("ETag", etag(o.Revision))
	h.Set("Cache-Control", "no-store")
	h.Set("X-Content-Type-Options", "nosniff")
	w.WriteHeader(http.StatusOK)
	_, _ = w.Write(o.Data) // the client went away; nothing useful to do
}

// handlePutObject is the compare-and-set write. Exactly one condition:
// If-None-Match: * (create only if absent) or If-Match: <revision> (replace
// only that revision). Neither is 428, both is 400. A failed condition is
// 412 (Helium's kConflict); the check and the write share one transaction.
func (s *Server) handlePutObject(w http.ResponseWriter, r *http.Request) {
	vault, id, ok := objectPath(w, r)
	if !ok {
		return
	}
	inm, hasINM := r.Header["If-None-Match"]
	im, hasIM := r.Header["If-Match"]
	var ifMatch *string
	switch {
	case hasINM && hasIM:
		writeError(w, http.StatusBadRequest, "send If-None-Match or If-Match, not both")
		return
	case hasINM:
		if len(inm) != 1 || strings.TrimSpace(inm[0]) != "*" {
			writeError(w, http.StatusBadRequest, "If-None-Match must be *")
			return
		}
	case hasIM:
		rev, ok := parseIfMatch(strings.Join(im, ","))
		if !ok {
			writeError(w, http.StatusBadRequest, "bad If-Match")
			return
		}
		ifMatch = &rev
	default:
		writeError(w, http.StatusPreconditionRequired, "If-None-Match: * or If-Match required")
		return
	}
	var epoch *int64
	if v := r.Header.Get("X-Retention-Epoch"); v != "" {
		n, err := strconv.ParseInt(strings.TrimSpace(v), 10, 64)
		if err != nil || n < 0 || n > maxRetentionVal {
			writeError(w, http.StatusBadRequest, "bad X-Retention-Epoch")
			return
		}
		epoch = &n
	}
	if r.ContentLength > maxObjectBytes {
		writeError(w, http.StatusRequestEntityTooLarge, "object over 16 MiB")
		return
	}
	done, ok := s.acquireObjectSlot(w, r)
	if !ok {
		return
	}
	defer done()
	data, tooBig, err := readObjectBody(r.Body, r.ContentLength)
	if tooBig {
		writeError(w, http.StatusRequestEntityTooLarge, "object over 16 MiB")
		return
	}
	if err != nil {
		writeError(w, http.StatusBadRequest, "bad body")
		return
	}
	rev, err := newRevision()
	if err != nil {
		s.Log.Error("objects: revision failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	err = s.Store.PutObject(r.Context(), store.PutRequest{
		AccountID: claimsFrom(r).Sub, VaultUUID: vault, ID: id, Data: data,
		IfMatch: ifMatch, RetentionEpoch: epoch, NewRevision: rev, Now: s.Now().Unix(),
	})
	switch {
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusNotFound, "not found")
		return
	case errors.Is(err, store.ErrConflict):
		writeError(w, http.StatusPreconditionFailed, "condition failed")
		return
	case errors.Is(err, store.ErrQuota):
		writeError(w, http.StatusInsufficientStorage, "quota exceeded")
		return
	case err != nil:
		s.Log.Error("objects: write failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("ETag", etag(rev))
	writeJSON(w, http.StatusOK, map[string]string{"revision": rev})
}

type collectReq struct {
	MinEpoch *int64 `json:"min_epoch"`
}

// handleCollect records the vault's retention floor; the maintenance job
// deletes objects whose retention_epoch is below it.
func (s *Server) handleCollect(w http.ResponseWriter, r *http.Request) {
	vault := r.PathValue("uuid")
	if !validVaultUUID(vault) {
		writeError(w, http.StatusNotFound, "not found")
		return
	}
	var req collectReq
	if !decodeJSON(w, r, &req) {
		return
	}
	if req.MinEpoch == nil || *req.MinEpoch < 0 || *req.MinEpoch > maxRetentionVal {
		writeError(w, http.StatusBadRequest, "bad request")
		return
	}
	err := s.Store.Collect(r.Context(), claimsFrom(r).Sub, vault, *req.MinEpoch)
	switch {
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusNotFound, "not found")
		return
	case err != nil:
		s.Log.Error("vaults: collect failed", "err", err)
		writeError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(http.StatusNoContent)
}
