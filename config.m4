PHP_ARG_ENABLE([swerve],
  [whether to enable swerve support],
  [AS_HELP_STRING([--enable-swerve], [Enable swerve (requests under a host object, include_global(), memo, stat cache, GC grace)])],
  [no])

if test "$PHP_SWERVE" != "no"; then
  swerve_vernum=`$PHP_CONFIG --vernum 2>/dev/null`
  if test -n "$swerve_vernum" && test "$swerve_vernum" -lt 80300; then
    swerve_ver=`$PHP_CONFIG --version`
    AC_MSG_ERROR([ext-swerve needs PHP 8.3 or newer, this is PHP $swerve_ver.])
  fi
  AC_DEFINE(HAVE_SWERVE, 1, [ swerve extension enabled ])
  PHP_CHECK_LIBRARY(rt, shm_open, [PHP_ADD_LIBRARY(rt, 1, SWERVE_SHARED_LIBADD)])
  PHP_SUBST(SWERVE_SHARED_LIBADD)
  PHP_NEW_EXTENSION(swerve, swerve.c, $ext_shared,, -DZEND_ENABLE_STATIC_TSRMLS_CACHE=1)
  PHP_ADD_MAKEFILE_FRAGMENT
  dnl built into PHP (ext/swerve): php_session_flush() and the rest are linked, not looked up
  dnl at run time, so session must be built in too; phasync and pcntl, when built in, start first
  PHP_ADD_EXTENSION_DEP(swerve, session)
  PHP_ADD_EXTENSION_DEP(swerve, phasync, true)
  PHP_ADD_EXTENSION_DEP(swerve, pcntl, true)
fi
