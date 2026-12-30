// Command server runs eg-sync, Xenon's end-to-end encrypted sync server
// (architecture.md §4.2, §5.2), or with the `invite` subcommand creates an
// invite for one email (owner use).
//
// Purpose: wire config → store → API, serve with timeouts, and stop
// gracefully on SIGINT/SIGTERM so in-flight requests (and SQLite
// transactions) finish before exit.
//
//	server                       run the HTTP server
//	server invite -email a@b.c   print a new invite code once (valid -days, default 7)
//	server healthcheck           exit 0 if this container's /health answers 200
//	                             (the image is distroless: no curl for Docker)
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"net"
	"net/http"
	"os"
	"os/signal"
	"strconv"
	"syscall"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/api"
	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/config"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// version is set at build time: -ldflags "-X main.version=1.2.3".
var version = "dev"

func main() {
	log := slog.New(slog.NewJSONHandler(os.Stdout, nil))
	if err := run(os.Args[1:], log, os.Stdout); err != nil {
		log.Error("eg-sync stopped", "err", err)
		os.Exit(1)
	}
}

// run picks the subcommand. Split from main so a test could drive it.
func run(args []string, log *slog.Logger, out io.Writer) error {
	cfg, err := config.FromEnv()
	if err != nil {
		return err // names the missing vars, never their values
	}
	if len(args) > 0 && args[0] == "invite" {
		return runInvite(args[1:], cfg, out)
	}
	if len(args) > 0 && args[0] == "healthcheck" {
		return healthcheck(cfg.Port)
	}
	return serve(cfg, log)
}

// runInvite stores the hash of a fresh invite bound to -email and prints the
// code once. Only the hash is kept, so a lost code means a new invite.
func runInvite(args []string, cfg config.Config, out io.Writer) error {
	fs := flag.NewFlagSet("invite", flag.ContinueOnError)
	email := fs.String("email", "", "email the invite is bound to")
	days := fs.Int("days", 7, "days until the invite expires (1-90)")
	if err := fs.Parse(args); err != nil {
		return err
	}
	e := auth.NormalizeEmail(*email)
	if !auth.ValidEmail(e) {
		return errors.New("invite: -email is required and must look like an email")
	}
	if *days < 1 || *days > 90 {
		return errors.New("invite: -days must be 1-90")
	}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	st, err := store.Open(ctx, cfg.DBPath)
	if err != nil {
		return err
	}
	defer st.Close()
	code, hash, err := auth.NewInviteCode()
	if err != nil {
		return err
	}
	exp := time.Now().Add(time.Duration(*days) * 24 * time.Hour)
	if err := st.CreateInvite(ctx, hash, e, exp.Unix()); err != nil {
		return err
	}
	_, err = fmt.Fprintf(out, "invite for %s (expires %s):\n%s\n", e, exp.UTC().Format(time.RFC3339), code)
	return err
}

// healthcheck asks the local server's /health with a short timeout.
func healthcheck(port int) error {
	c := &http.Client{Timeout: 3 * time.Second}
	res, err := c.Get("http://" + net.JoinHostPort("127.0.0.1", strconv.Itoa(port)) + "/health")
	if err != nil {
		return fmt.Errorf("healthcheck: %w", err)
	}
	defer res.Body.Close()
	_, _ = io.Copy(io.Discard, io.LimitReader(res.Body, 4<<10))
	if res.StatusCode != http.StatusOK {
		return fmt.Errorf("healthcheck: status %d", res.StatusCode)
	}
	return nil
}

// pruneLoop deletes login_attempts rows whose wait ended more than 24 h ago,
// once at start and then hourly, until ctx ends (shutdown). Each pass has
// its own timeout (rule R7) and a failure is logged, never fatal.
func pruneLoop(ctx context.Context, st *store.Store, log *slog.Logger) {
	prune := func() {
		pctx, cancel := context.WithTimeout(ctx, 30*time.Second)
		defer cancel()
		n, err := st.PruneAttempts(pctx, time.Now().Add(-24*time.Hour).Unix())
		if err != nil {
			log.Error("prune login_attempts", "err", err)
			return
		}
		log.Info("pruned login_attempts", "rows", n)
	}
	prune()
	t := time.NewTicker(time.Hour)
	defer t.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
			prune()
		}
	}
}

// serve runs the HTTP server until a signal, then drains for up to 15 s.
func serve(cfg config.Config, log *slog.Logger) error {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()

	openCtx, cancel := context.WithTimeout(ctx, 30*time.Second)
	st, err := store.Open(openCtx, cfg.DBPath)
	cancel()
	if err != nil {
		return err
	}
	defer func() {
		if err := st.Close(); err != nil {
			log.Error("close store", "err", err)
		}
	}()

	hasher, err := auth.NewHasher(auth.DefaultHashParams)
	if err != nil {
		return err
	}
	srv := api.New(api.Server{
		Store: st, Hasher: hasher, Tokens: auth.NewTokens(cfg.JWTSecret),
		PreloginSecret: cfg.PreloginSecret, Log: log, Version: version, TrustedProxies: cfg.TrustedProxies,
	})
	// Listens on every interface at EG_SYNC_PORT on purpose: eg-sync runs in
	// Docker on an internal network behind the nginx edge (§5.2), so the
	// container port is never published to the internet, and binding to
	// localhost would make it unreachable from the nginx container. No extra
	// listen-address variable is needed.
	addr := net.JoinHostPort("", strconv.Itoa(cfg.Port))
	hs := api.NewHTTPServer(addr, srv.Handler(), log)

	// The prune loop must end before the deferred st.Close runs.
	pruneDone := make(chan struct{})
	go func() { pruneLoop(ctx, st, log); close(pruneDone) }()
	defer func() { stop(); <-pruneDone }()

	errCh := make(chan error, 1)
	go func() {
		log.Info("eg-sync listening", "addr", addr, "version", version, "db", cfg.DBPath)
		errCh <- hs.ListenAndServe()
	}()

	select {
	case err := <-errCh:
		if errors.Is(err, http.ErrServerClosed) {
			return nil
		}
		return err
	case <-ctx.Done():
	}
	log.Info("eg-sync shutting down")
	shutCtx, cancelShut := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancelShut()
	if err := hs.Shutdown(shutCtx); err != nil {
		return fmt.Errorf("shutdown: %w", err)
	}
	return nil
}
