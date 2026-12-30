// Purpose: P4-T test of one maintenance run on a temp database: backup file
// written (0600, passes quick_check), old backups pruned by name only,
// deleted accounts purged after 24 h, collected objects removed, and the
// rclone upload called with separate arguments (a fake rclone script).
package main

import (
	"context"
	"io"
	"log/slog"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

var quiet = slog.New(slog.NewJSONHandler(io.Discard, nil))

func TestParse(t *testing.T) {
	env := map[string]string{"EG_SYNC_DB_PATH": "/data/eg-sync.db"}
	get := func(k string) string { return env[k] }
	o, err := parse(nil, get, io.Discard)
	if err != nil || o.BackupDir != filepath.Join("/data", "backups") || o.KeepDays != 7 || o.Only != "all" {
		t.Fatalf("defaults = %+v %v", o, err)
	}
	for _, args := range [][]string{{"-keep-days", "0"}, {"-only", "purge"}, {"extra"}} {
		if _, err := parse(args, get, io.Discard); err == nil {
			t.Fatalf("%v: want error", args)
		}
	}
	for _, bad := range []string{"-flag", "a b", "remote:../x;rm"} {
		env["EG_BACKUP_REMOTE"] = bad
		if _, err := parse(nil, get, io.Discard); err == nil {
			t.Fatalf("remote %q accepted", bad)
		}
	}
	env["EG_BACKUP_REMOTE"] = "b2crypt:xenon/eg-sync"
	if _, err := parse(nil, get, io.Discard); err != nil {
		t.Fatal(err)
	}
}

func TestRunOnTempDB(t *testing.T) {
	dir := t.TempDir()
	db := filepath.Join(dir, "eg-sync.db")
	ctx := context.Background()
	now := time.Unix(1_800_000_000, 0)

	st, err := store.Open(ctx, db)
	if err != nil {
		t.Fatal(err)
	}
	seedAccount(t, st, "gone", "g@x.com", now.Add(-48*time.Hour).Unix())
	seedAccount(t, st, "fresh", "f@x.com", now.Add(-time.Hour).Unix())
	seedAccount(t, st, "live", "l@x.com", 0)
	vault := "0f8fad5b-d9cb-469f-a165-70867728950e"
	if _, _, err := st.CreateVault(ctx, "live", store.Vault{UUID: vault, Name: "v"}, now.Unix()); err != nil {
		t.Fatal(err)
	}
	for i, ep := range []int64{1, 5} {
		e := ep
		if err := st.PutObject(ctx, store.PutRequest{AccountID: "live", VaultUUID: vault, ID: []string{"old", "new"}[i],
			Data: []byte("x"), RetentionEpoch: &e, NewRevision: "r", Now: now.Unix()}); err != nil {
			t.Fatal(err)
		}
	}
	if err := st.PutObject(ctx, store.PutRequest{AccountID: "live", VaultUUID: vault, ID: "head", Data: []byte("h"), NewRevision: "r"}); err != nil {
		t.Fatal(err)
	}
	if err := st.Collect(ctx, "live", vault, 3); err != nil {
		t.Fatal(err)
	}
	_ = st.Close()

	backups := filepath.Join(dir, "backups")
	if err := os.MkdirAll(backups, 0o700); err != nil {
		t.Fatal(err)
	}
	oldName := "eg-sync-" + now.Add(-31*24*time.Hour).UTC().Format(backupStamp) + ".db"
	keepName := "eg-sync-" + now.Add(-29*24*time.Hour).UTC().Format(backupStamp) + ".db"
	for _, n := range []string{oldName, keepName, "notes.txt"} {
		if err := os.WriteFile(filepath.Join(backups, n), []byte("x"), 0o600); err != nil {
			t.Fatal(err)
		}
	}

	o := options{DBPath: db, BackupDir: backups, KeepDays: 30, Only: "all", Now: func() time.Time { return now }}
	if runtime.GOOS != "windows" {
		// A fake rclone that records its arguments, one per line.
		fake := filepath.Join(dir, "rclone")
		script := "#!/bin/sh\nfor a in \"$@\"; do echo \"$a\"; done > \"" + filepath.Join(dir, "rclone.args") + "\"\n"
		if err := os.WriteFile(fake, []byte(script), 0o700); err != nil {
			t.Fatal(err)
		}
		o.Remote, o.Rclone = "offsite", fake
	}
	if err := run(ctx, o, quiet); err != nil {
		t.Fatal(err)
	}

	name := "eg-sync-" + now.UTC().Format(backupStamp) + ".db"
	path := filepath.Join(backups, name)
	info, err := os.Stat(path)
	if err != nil {
		t.Fatalf("backup missing: %v", err)
	}
	if runtime.GOOS != "windows" && info.Mode().Perm() != 0o600 {
		t.Fatalf("backup mode = %v", info.Mode().Perm())
	}
	if res, err := store.CheckFile(ctx, path); err != nil || res != "ok" {
		t.Fatalf("backup check = %q %v", res, err)
	}
	for n, want := range map[string]bool{oldName: false, keepName: true, "notes.txt": true} {
		if _, err := os.Stat(filepath.Join(backups, n)); (err == nil) != want {
			t.Fatalf("%s present = %v, want %v", n, err == nil, want)
		}
	}
	if runtime.GOOS != "windows" {
		got, err := os.ReadFile(filepath.Join(dir, "rclone.args"))
		if err != nil {
			t.Fatal(err)
		}
		want := strings.Join([]string{"copyto", "--", path, "offsite:eg-sync/" + name}, "\n") + "\n"
		if string(got) != want {
			t.Fatalf("rclone args = %q, want %q", got, want)
		}
	}

	st, err = store.Open(ctx, db)
	if err != nil {
		t.Fatal(err)
	}
	defer st.Close()
	// The purged account's email is free again; the one deleted an hour ago
	// still holds its row (purge waits 24 h).
	for email, free := range map[string]bool{"g@x.com": true, "f@x.com": false} {
		if err := st.CreateInvite(ctx, "again-"+email, email, 1<<40); err != nil {
			t.Fatal(err)
		}
		a := store.Account{ID: "again-" + email, Email: email, AuthHash: "h", KDFSalt: []byte("s"), KDFParams: "{}",
			WrappedDataKey: []byte("w"), RecoveryAuthHash: "r", RecoveryWrappedDataKey: []byte("rw")}
		err := st.Register(ctx, "again-"+email, a, 2)
		if (err == nil) != free {
			t.Fatalf("%s re-register err = %v, want free=%v", email, err, free)
		}
	}
	if _, err := st.AccountByEmail(ctx, "l@x.com"); err != nil {
		t.Fatalf("live account touched: %v", err)
	}
	for id, want := range map[string]bool{"old": false, "new": true, "head": true} {
		_, err := st.GetObject(ctx, "live", vault, id, 1<<20)
		if (err == nil) != want {
			t.Fatalf("object %s exists = %v, want %v", id, err == nil, want)
		}
	}
	// The backup holds the pre-purge state (backup runs first, §7).
	bk, err := store.Open(ctx, path)
	if err != nil {
		t.Fatal(err)
	}
	defer bk.Close()
	if _, err := bk.GetObject(ctx, "live", vault, "old", 1<<20); err != nil {
		t.Fatalf("backup lacks the pre-collect object: %v", err)
	}
}

// seedAccount adds an account; deletedAt > 0 marks it deleted then.
func seedAccount(t *testing.T, st *store.Store, id, email string, deletedAt int64) {
	t.Helper()
	ctx := context.Background()
	if err := st.CreateInvite(ctx, "inv-"+id, email, 1<<40); err != nil {
		t.Fatal(err)
	}
	a := store.Account{ID: id, Email: email, AuthHash: "h", KDFSalt: []byte("s"), KDFParams: "{}",
		WrappedDataKey: []byte("w"), RecoveryAuthHash: "r", RecoveryWrappedDataKey: []byte("rw")}
	if err := st.Register(ctx, "inv-"+id, a, 1); err != nil {
		t.Fatal(err)
	}
	if deletedAt > 0 {
		if err := st.MarkAccountDeleted(ctx, id, deletedAt); err != nil {
			t.Fatal(err)
		}
	}
}

// Review item 9: the job never creates or migrates a database.
func TestRunRefusesMissingOrOtherSchema(t *testing.T) {
	dir := t.TempDir()
	ctx := context.Background()
	o := options{DBPath: filepath.Join(dir, "missing.db"), BackupDir: filepath.Join(dir, "b"), KeepDays: 7, Only: "all", Now: time.Now}
	if err := run(ctx, o, quiet); err == nil {
		t.Fatal("missing database accepted")
	}
	if _, err := os.Stat(o.DBPath); err == nil {
		t.Fatal("a missing database was created")
	}
	o.DBPath = filepath.Join(dir, "newer.db")
	st, err := store.Open(ctx, o.DBPath)
	if err != nil {
		t.Fatal(err)
	}
	if err := st.MarkSchemaForTest(ctx, 999); err != nil {
		t.Fatal(err)
	}
	_ = st.Close()
	if err := run(ctx, o, quiet); err == nil || !strings.Contains(err.Error(), "schema version") {
		t.Fatalf("other schema = %v, want a schema mismatch", err)
	}
}
