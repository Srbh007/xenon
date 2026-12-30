// Command maintenance is eg-sync's daily server-maintenance job
// (architecture.md §7, cron 03:00 IST). One run, in this order:
//
//  1. online backup of the live database (VACUUM INTO) to -backup-dir,
//     checked with quick_check, optionally copied off the server with rclone
//     to EG_BACKUP_REMOTE, then local backups older than -keep-days (7) pruned
//  2. purge accounts marked deleted more than 24 h ago (cascades to their
//     devices, tokens, vaults and objects)
//  3. delete expired refresh tokens and invites, and login_attempts whose
//     wait ended more than 24 h ago
//  4. delete vault objects below their vault's collected min_epoch
//
// Every step has its own timeout; a failed step is logged and the next one
// still runs, and the exit code is 1 if any step failed (so cron mail or a
// monitor sees it). It needs only EG_SYNC_DB_PATH, never the server's
// secrets. It opens the database without migrating and stops if the schema
// version isn't the one it was built for (store.OpenExisting). Logs are JSON lines with counts only: no ids, emails or keys.
//
//	maintenance [-only all|backup] [-backup-dir DIR] [-keep-days 7]
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"regexp"
	"strings"
	"syscall"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// Fixed policy from architecture.md §5.2 / §6.3 / §7.
const (
	deleteGrace   = 24 * time.Hour // account data is purged within 24 h
	attemptsGrace = 24 * time.Hour // same cutoff as the server's hourly prune
	backupPrefix  = "eg-sync-"
	backupSuffix  = ".db"
	backupStamp   = "20060102T150405Z"
)

var (
	backupName = regexp.MustCompile(`^eg-sync-(\d{8}T\d{6}Z)\.db$`)
	// An rclone remote name, optionally with a path: "name" or "name:dir/sub".
	// No leading '-' (it would read as a flag) and no spaces.
	remoteRe = regexp.MustCompile(`^[A-Za-z0-9_][A-Za-z0-9_-]*(:[A-Za-z0-9._/-]*)?$`)
)

// options is one run's settings.
type options struct {
	DBPath    string
	BackupDir string
	KeepDays  int
	Only      string // "all" or "backup"
	Remote    string // EG_BACKUP_REMOTE, "" = no off-server copy
	Rclone    string // rclone binary; "" = look it up in PATH
	Now       func() time.Time
}

func main() {
	log := slog.New(slog.NewJSONHandler(os.Stdout, nil))
	opts, err := parse(os.Args[1:], os.Getenv, os.Stderr)
	if err != nil {
		log.Error("maintenance: bad arguments", "err", err)
		os.Exit(2)
	}
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	if err := run(ctx, opts, log); err != nil {
		log.Error("maintenance finished with errors", "err", err)
		os.Exit(1)
	}
	log.Info("maintenance finished")
}

// parse reads flags and env. Split from main for tests.
func parse(args []string, getenv func(string) string, errOut io.Writer) (options, error) {
	fs := flag.NewFlagSet("maintenance", flag.ContinueOnError)
	fs.SetOutput(errOut)
	db := strings.TrimSpace(getenv("EG_SYNC_DB_PATH"))
	if db == "" {
		db = "eg-sync.db"
	}
	o := options{DBPath: db, Remote: strings.TrimSpace(getenv("EG_BACKUP_REMOTE")), Now: time.Now}
	fs.StringVar(&o.BackupDir, "backup-dir", "", "folder for local backups (default: backups/ next to the database)")
	fs.IntVar(&o.KeepDays, "keep-days", 7, "delete local backups older than this many days (1-365)")
	fs.StringVar(&o.Only, "only", "all", "all = every step; backup = step 1 only (used by deploy)")
	if err := fs.Parse(args); err != nil {
		return options{}, err
	}
	if fs.NArg() > 0 {
		return options{}, fmt.Errorf("unexpected argument %q", fs.Arg(0))
	}
	if o.BackupDir == "" {
		o.BackupDir = filepath.Join(filepath.Dir(o.DBPath), "backups")
	}
	if o.KeepDays < 1 || o.KeepDays > 365 {
		return options{}, errors.New("-keep-days must be 1-365")
	}
	if o.Only != "all" && o.Only != "backup" {
		return options{}, errors.New("-only must be all or backup")
	}
	if o.Remote != "" && !remoteRe.MatchString(o.Remote) {
		// The value itself is not echoed: it may hold a bucket name.
		return options{}, errors.New("EG_BACKUP_REMOTE must be an rclone remote like name or name:path")
	}
	return o, nil
}

// run does one maintenance pass and joins the errors of failed steps.
func run(ctx context.Context, o options, log *slog.Logger) error {
	openCtx, cancel := context.WithTimeout(ctx, 30*time.Second)
	st, err := store.OpenExisting(openCtx, o.DBPath)
	cancel()
	if err != nil {
		return err
	}
	defer st.Close()

	var errs []error
	step := func(name string, limit time.Duration, fn func(context.Context) error) {
		sctx, cancel := context.WithTimeout(ctx, limit)
		defer cancel()
		start := time.Now()
		if err := fn(sctx); err != nil {
			log.Error("step failed", "step", name, "err", err)
			errs = append(errs, fmt.Errorf("%s: %w", name, err))
			return
		}
		log.Info("step done", "step", name, "ms", time.Since(start).Milliseconds())
	}

	step("backup", 15*time.Minute, func(c context.Context) error { return backup(c, st, o, log) })
	if o.Only == "backup" {
		return errors.Join(errs...)
	}
	now := o.Now()
	step("purge-deleted-accounts", 10*time.Minute, func(c context.Context) error {
		n, err := st.PurgeDeletedAccounts(c, now.Add(-deleteGrace).Unix())
		log.Info("purged accounts", "rows", n)
		return err
	})
	step("purge-expired", 5*time.Minute, func(c context.Context) error {
		t, i, a, err := st.PurgeExpired(c, now.Unix(), now.Add(-attemptsGrace).Unix())
		log.Info("purged expired", "refresh_tokens", t, "invites", i, "login_attempts", a)
		return err
	})
	step("collect-objects", 10*time.Minute, func(c context.Context) error {
		n, err := st.CollectObjects(c)
		log.Info("collected objects", "rows", n)
		return err
	})
	return errors.Join(errs...)
}

// backup writes, checks, uploads and prunes. The file is 0600 in a 0700
// folder: it holds only ciphertext, wrapped keys and hashes, but still.
func backup(ctx context.Context, st *store.Store, o options, log *slog.Logger) error {
	// Why umask first: VACUUM INTO creates the file with the process umask,
	// so without it the copy would be readable by others until the chmod.
	restrictUmask()
	if err := os.MkdirAll(o.BackupDir, 0o700); err != nil {
		return fmt.Errorf("backup dir: %w", err)
	}
	name := backupPrefix + o.Now().UTC().Format(backupStamp) + backupSuffix
	path := filepath.Join(o.BackupDir, name)
	if err := st.BackupTo(ctx, path); err != nil {
		return err
	}
	if err := os.Chmod(path, 0o600); err != nil {
		return fmt.Errorf("chmod backup: %w", err)
	}
	res, err := store.CheckFile(ctx, path)
	if err != nil {
		return err
	}
	if res != "ok" {
		return fmt.Errorf("backup failed quick_check: %s", res)
	}
	info, err := os.Stat(path)
	if err != nil {
		return fmt.Errorf("stat backup: %w", err)
	}
	log.Info("backup written", "file", name, "bytes", info.Size())

	var errs []error
	if o.Remote != "" {
		if err := upload(ctx, o, path, name); err != nil {
			errs = append(errs, err)
		} else {
			log.Info("backup copied off the server", "file", name)
		}
	}
	n, err := prune(o.BackupDir, o.Now().Add(-time.Duration(o.KeepDays)*24*time.Hour))
	if err != nil {
		errs = append(errs, err)
	}
	log.Info("old backups pruned", "files", n)
	return errors.Join(errs...)
}

// upload copies the backup with `rclone copyto -- <file> <remote>`. No
// shell: every value is its own argument. rclone reads its credentials from
// its own config or RCLONE_CONFIG_* env; this program never sees or logs
// them, and rclone's output is not logged (it can name buckets and paths).
// Old remote copies are expired by the target's own lifecycle rule, since
// the credentials are write-only (§6.3).
func upload(ctx context.Context, o options, path, name string) error {
	bin := o.Rclone
	if bin == "" {
		p, err := exec.LookPath("rclone")
		if err != nil {
			return errors.New("EG_BACKUP_REMOTE is set but rclone is not installed (use the maintenance image)")
		}
		bin = p
	}
	dest := o.Remote
	if !strings.Contains(dest, ":") {
		dest += ":eg-sync"
	}
	dest = strings.TrimRight(dest, "/") + "/" + name
	cmd := exec.CommandContext(ctx, bin, "copyto", "--", path, dest)
	cmd.Stdout, cmd.Stderr = io.Discard, io.Discard
	if err := cmd.Run(); err != nil {
		return fmt.Errorf("rclone copyto: %w", err)
	}
	return nil
}

// prune deletes our own backup files (by exact name pattern) whose stamp is
// before cutoff. Anything else in the folder is left alone.
func prune(dir string, cutoff time.Time) (int, error) {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return 0, fmt.Errorf("read backup dir: %w", err)
	}
	n := 0
	var errs []error
	for _, e := range entries {
		m := backupName.FindStringSubmatch(e.Name())
		if m == nil || !e.Type().IsRegular() {
			continue
		}
		t, err := time.Parse(backupStamp, m[1])
		if err != nil || !t.Before(cutoff) {
			continue
		}
		if err := os.Remove(filepath.Join(dir, e.Name())); err != nil {
			errs = append(errs, fmt.Errorf("remove old backup: %w", err))
			continue
		}
		n++
	}
	return n, errors.Join(errs...)
}
