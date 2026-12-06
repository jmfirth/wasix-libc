// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <sys/ioctl.h>
#include <_/cdefs.h> /* __arraycount */

#include <wasi/api.h>
#include <errno.h>
#include <stdarg.h>
#include <memory.h>
#include <termios.h>
#include <wasi/libc.h>
#ifdef __linux__
#include <fcntl.h>
#include <stdint.h>
#include "fbx_variadic.h"
#endif

int ioctl(int fildes, int request, ...) {
  switch (request) {
    case FIONREAD: {
      // Poll the file descriptor to determine how many bytes can be read.
      __wasi_subscription_t subscriptions[2] = {
          {
              .u.tag = __WASI_EVENTTYPE_FD_READ,
              .u.u.fd_read.file_descriptor = fildes,
          },
      };
      __wasi_event_t events[__arraycount(subscriptions)];
      __wasi_size_t nevents;
      __wasi_errno_t error = __wasi_poll_oneoff(
          subscriptions, events, __arraycount(subscriptions), &nevents);
      if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
      }

      // Location where result should be written.
      va_list ap;
      va_start(ap, request);
      int *result = va_arg(ap, int *);
      va_end(ap);

      // Extract number of bytes for reading from poll results.
      for (size_t i = 0; i < nevents; ++i) {
        __wasi_event_t *event = &events[i];
        if (event->error != 0) {
          errno = __wasilibc_errno_from_wasi(event->error);
          return -1;
        }
        if (event->type == __WASI_EVENTTYPE_FD_READ) {
          *result = event->fd_readwrite.nbytes;
          return 0;
        }
      }

      // No data available for reading.
      *result = 0;
      return 0;
    }
    case FIONBIO: {
      // Obtain the current file descriptor flags.
      __wasi_fdstat_t fds;
      __wasi_errno_t error = __wasi_fd_fdstat_get(fildes, &fds);
      if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
      }

      // Toggle the non-blocking flag based on the argument.
      va_list ap;
      va_start(ap, request);
      if (*va_arg(ap, const int *) != 0)
        fds.fs_flags |= __WASI_FDFLAGS_NONBLOCK;
      else
        fds.fs_flags &= ~__WASI_FDFLAGS_NONBLOCK;
      va_end(ap);

      // Update the file descriptor flags.
      error = __wasi_fd_fdstat_set_flags(fildes, fds.fs_flags);
      if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
      }
      return 0;
    }
#ifdef __linux__
    // firebox#B67 (SYS): Linux answers FIOCLEX and FIONCLEX for every
    // descriptor in do_vfs_ioctl, before any driver sees the request; they
    // are F_SETFD by another name (FD_CLOEXEC is the only descriptor flag).
    case FIOCLEX:
    case FIONCLEX:
      return fcntl(fildes, F_SETFD, request == FIOCLEX ? FD_CLOEXEC : 0);
#endif
    case TIOCGWINSZ: {
      va_list ap;
      va_start(ap, request);
      struct winsize *wsz = va_arg(ap, struct winsize *);
      va_end(ap);

      __wasi_tty_t tty;
      int r = __wasilibc_tty_get_for_fd(fildes, &tty);
      if (r != 0) {
        errno = __wasilibc_errno_from_wasi(r);
        return -1;
      }

      memset(wsz, 0, sizeof(struct winsize));
      wsz->ws_col = tty.cols;
      wsz->ws_row = tty.rows;
      wsz->ws_xpixel = tty.width;
      wsz->ws_ypixel = tty.height;
      return 0;
    }
    case TIOCSWINSZ: {
      va_list ap;
      va_start(ap, request);
      const struct winsize *wsz = va_arg(ap, const struct winsize *);
      va_end(ap);

      __wasi_tty_t tty;
      int error = __wasilibc_tty_get_for_fd(fildes, &tty);
      if (error) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
      }
      tty.cols = wsz->ws_col;
      tty.rows = wsz->ws_row;
      tty.width = wsz->ws_xpixel;
      tty.height = wsz->ws_ypixel;
      
      // Set the updated TTY settings
      int r = __wasi_tty_set(&tty);
      if (r != 0) {
        errno = __wasilibc_errno_from_wasi(r);
        return -1;
      }
      return 0;
    }
    default: {
      // firebox#712 (GUI O1): every ioctl the dedicated cases above don't
      // handle routes to the general WASIX fd_ioctl syscall, the Linux
      // "one syscall, per-driver handler" shape. This is what lets a real
      // program (fbterm, SDL fbcon, libinput) reach a device's ioctl table
      // — e.g. ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) reaches the
      // framebuffer device's handler. Previously this returned EINVAL,
      // which made every device ioctl unreachable from userspace.
      //
      // The host decodes the full _IOC(dir, type, nr, size) request and
      // marshals `argp` in the direction(s) the request encodes (see the
      // wasmer fork's fd_ioctl.rs). We pass `request` through unchanged
      // (cast to uint32_t — the encoded form Linux uses) and forward the
      // single pointer-or-integer argument. We deliberately treat the
      // variadic arg as a pointer (`void *`): every _IOC-encoded ioctl that
      // takes an argument takes a pointer to its struct, and an integer arg
      // (the rare _IO(...) with an int) is passed by-value as an int that
      // fits a pointer-width slot on wasm32 — the host reads only as many
      // bytes as the request's size field (or the device's arg-size hint)
      // declares, so a by-value int is harmless when size==0.
      va_list ap;
      va_start(ap, request);
      void *argp = va_arg(ap, void *);
      va_end(ap);
#ifdef __linux__
      // firebox#B16 F/L4b: the argument's type belongs to the request
      // (fbx_variadic.h FBX_VA_IOCTL). A by-value int request (TIOCSIG,
      // TIOCGPTPEER, ...) wrote 4 bytes, so on wasm64 only the low half of
      // the pointer-width read is the caller's; a NONE request wrote nothing.
      switch (request) {
#define FBX_IOCTL_ROW(req, kind, type) FBX_IOCTL_##kind(req)
#define FBX_IOCTL_I32(req) case req: argp = (void *)(uintptr_t)(unsigned)(uintptr_t)argp; break;
#define FBX_IOCTL_NONE(req) case req: argp = NULL; break;
#define FBX_IOCTL_PTR(req)
        FBX_VA_IOCTL(FBX_IOCTL_ROW)
#undef FBX_IOCTL_ROW
#undef FBX_IOCTL_I32
#undef FBX_IOCTL_NONE
#undef FBX_IOCTL_PTR
        default: break;
      }
#endif

      // The ioctl's integer return value (Linux ioctls return >= 0 on
      // success; getters/setters return 0). The host writes it here.
      int32_t ioctl_ret = 0;
      __wasi_errno_t error =
          __wasi_fd_ioctl(fildes, (uint32_t)request, argp, &ioctl_ret);
      if (error != 0) {
        // Linux ioctl() reports failure as -1 with errno set. A device that
        // doesn't implement the request yields ENOTTY ("inappropriate ioctl
        // for device"), exactly as on Linux.
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
      }
      // Success: return the driver's integer result (0 for the fb getters).
      return ioctl_ret;
    }
  }
}
