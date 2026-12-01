dnl Check for Linux SYS_futex
AC_CACHE_CHECK([for Linux futex syscall], [ac_cv_func_linux_futex], [
  AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
    #include <unistd.h>
    #include <sys/syscall.h>
    #include <linux/futex.h>
  ]], [[
    uint32_t val = 0;
    syscall(SYS_futex, &val, FUTEX_WAKE, 1, 0, 0, 0);
  ]])], [ac_cv_func_linux_futex=yes], [ac_cv_func_linux_futex=no])
])
AS_IF([test "x$ac_cv_func_linux_futex" = "xyes"], [
  AC_DEFINE([HAVE_LINUX_FUTEX], [1], [Define if Linux SYS_futex is available])
])

dnl Check for macOS __ulock_wait / __ulock_wake
AC_CACHE_CHECK([for macOS __ulock_wait], [ac_cv_func_macos_ulock], [
  AC_LINK_IFELSE([AC_LANG_PROGRAM([[
    #include <stdint.h>
    extern "C" int __ulock_wait(uint32_t op, void* addr, uint64_t val, uint32_t timeout);
    extern "C" int __ulock_wake(uint32_t op, void* addr, uint64_t wake_val);
  ]], [[
    uint32_t val = 0;
    __ulock_wake(3, &val, 0);
  ]])], [ac_cv_func_macos_ulock=yes], [ac_cv_func_macos_ulock=no])
])
AS_IF([test "x$ac_cv_func_macos_ulock" = "xyes"], [
  AC_DEFINE([HAVE_MACOS_ULOCK], [1], [Define if macOS __ulock_wait is available])
])

dnl Check for FreeBSD _umtx_op
AC_CACHE_CHECK([for FreeBSD _umtx_op], [ac_cv_func_freebsd_umtx], [
  AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
    #include <sys/types.h>
    #include <sys/umtx.h>
  ]], [[
    uint32_t val = 0;
    _umtx_op(&val, UMTX_OP_WAKE, 1, 0, 0);
  ]])], [ac_cv_func_freebsd_umtx=yes], [ac_cv_func_freebsd_umtx=no])
])
AS_IF([test "x$ac_cv_func_freebsd_umtx" = "xyes"], [
  AC_DEFINE([HAVE_FREEBSD_UMTX], [1], [Define if FreeBSD _umtx_op is available])
])

dnl Check for OpenBSD futex(2)
AC_CACHE_CHECK([for OpenBSD futex], [ac_cv_func_openbsd_futex], [
  AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
    #include <sys/time.h>
    #include <sys/futex.h>
  ]], [[
    volatile uint32_t val = 0;
    futex(&val, FUTEX_WAKE, 1, 0, 0);
  ]])], [ac_cv_func_openbsd_futex=yes], [ac_cv_func_openbsd_futex=no])
])
AS_IF([test "x$ac_cv_func_openbsd_futex" = "xyes"], [
  AC_DEFINE([HAVE_OPENBSD_FUTEX], [1], [Define if OpenBSD futex is available])
])
