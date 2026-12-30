//go:build !unix

// Purpose: no umask outside Unix; the backup folder is created 0700 and the
// file is chmodded 0600 right after it is written.
package main

func restrictUmask() {}
