//go:build unix

// Purpose: on Linux (the server), make new files private (umask 077)
// before the backup is written.
package main

import "syscall"

func restrictUmask() { syscall.Umask(0o077) }
