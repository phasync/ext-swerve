# Changelog

## 0.1.1

- A request whose client left (a failed `write()`, `ignore_user_abort` off) releases its variables as it ends, as PHP does when an aborted script ends: their destructors run at the write that found the client gone. They were kept until the process ended, so whatever they held stayed taken: under `Swerve\Server`, each abandoned stream kept its slot of a limited resource for good (phasync/swerve#137). The request now ends with `exit()`'s unwind, which releases each frame as it leaves it and still runs no `catch` and no `finally`; `sapi()` ends only that request, as before. A write that fails outside the code `sapi()` runs (in another coroutine of the request, or while an exception unwinds) ends it as before.
- A form POST no longer kills the worker on PHP 8.3.0 to 8.3.35 (`undefined symbol: sapi_read_post_data`): PHP exports that function only from 8.3.36 and 8.4, and the 8.3 binaries, built on 8.3.36+, called it. On 8.3 ext-swerve has its own copy now.
- The stat cache no longer uses `strlcpy()`, which PHP's headers turn into `php_strlcpy()` on Debian 12 (where the release binaries are built) and which PHP on the Debian 13 images (the default official images) does not export: the first file change under a watched directory would have failed with an undefined symbol.
- CI builds as the release does and loads the binaries, every symbol resolved at once, on each minor's first and current official image, and runs the form POST tests there (`tools/check-other-images.sh`).
- `X-Powered-By` names the running PHP version, not the version of the PHP headers the binary was built with.
- Release binaries for PIE are `.tgz` archives instead of `.zip`: PIE opens a `.zip` only with ext-zip or `unzip`, which the official Docker images lack, and PIE 1.6 then built from source.
- README: who needs ext-swerve (Swerve installs it itself), the split from ext-phasync at 2.1.0, `unzip` for PIE on the official images, installing into one project with charm/composer-pie.

## 0.1.0

Split out of [ext-phasync](https://github.com/phasync/ext-phasync) at its commit `ffeff6c` (2.0.9 plus
"a request's ini changes are undone when the worker has no request left"), which keeps the event loop
side (`Suspension`, the poller, the blocking-call overrides, the thread pool, preemption, Scope).

Moved here, renamed:

- `phasync\ext\sapi()`, `run_next()`, `dup2()`, `include_global()`, `memo_stats()`, `gc_grace_stats()`,
  `stat_cache_stats()` are now `Swerve\ext\...`.
- `phasync.memo_memory`, `memo_min_ns`, `stat_cache`, `stat_cache_watches`, `test_stat_cache_untrusted`,
  `gc_grace` are now `swerve.*`.
- The `run`/`begin`/`finish` keywords were not moved (they stay on ext-phasync's `parked/keywords` branch).

Changed by the split:

- ext-swerve loads after ext-phasync (and Scope, ext/session, pcntl) whatever the order in `php.ini`; it also
  loads without ext-phasync, then `sapi()` works for requests that never suspend.
- The stat cache no longer relies on ext-phasync telling it about this process's writes: it chains its own
  hooks on `php_stream_stdio_ops` (write, close, truncate) and on `exec()`, `system()`, `passthru()`,
  `shell_exec()`, `proc_close()`, `pclose()` and `pcntl_wait*()`.
- Pre-packaged binaries for PIE (`php_swerve-<version>_php<X.Y>-<arch>-<os>-<libc>-<nts|zts>.zip`) on the releases.

Platforms:

- PHP 8.3 to 8.6, NTS and ZTS (one PHP thread per process: the CLI, Docker's images, whose `-cli` is ZTS from
  8.6). The releases carry binaries for each (`-nts.zip` and `-zts.zip`, 48 in all).
- It also builds into PHP itself (`ext/swerve` with `--enable-swerve`, as an embedding build does), which
  needs ext/session built in too ([ext-phasync#26](https://github.com/phasync/ext-phasync/issues/26)).
