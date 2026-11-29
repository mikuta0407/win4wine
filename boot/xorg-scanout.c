/* Keep the displayed KMS framebuffer available for the shutdown splash. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <linux/kd.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static int (*remove_fb)(int, uint32_t);
static int (*close_fb)(int, uint32_t);
static int (*system_ioctl)(int, unsigned long, ...);
static atomic_bool scanout_retained;

__attribute__((constructor))
static void resolve_symbols(void)
{
    remove_fb = dlsym(RTLD_NEXT, "drmModeRmFB");
    close_fb = dlsym(RTLD_NEXT, "drmModeCloseFB");
    system_ioctl = dlsym(RTLD_NEXT, "ioctl");
}

int drmModeRmFB(int fd, uint32_t framebuffer)
{
    if (!remove_fb) {
        errno = ENOSYS;
        return -1;
    }
    if (close_fb && access("/run/win4wine-plymouth-drm-hold", F_OK) == 0 &&
        close_fb(fd, framebuffer) == 0) {
        atomic_store_explicit(&scanout_retained, true, memory_order_relaxed);
        return 0;
    }
    return remove_fb(fd, framebuffer);
}

int ioctl(int fd, unsigned long request, ...)
{
    va_list args;
    va_start(args, request);
    void *argument = va_arg(args, void *);
    va_end(args);

    if (request == KDSETMODE && (uintptr_t)argument == KD_TEXT &&
        atomic_load_explicit(&scanout_retained, memory_order_relaxed)) {
        struct stat terminal;
        if (fstat(fd, &terminal) == 0 && S_ISCHR(terminal.st_mode) &&
            major(terminal.st_rdev) == 4 && minor(terminal.st_rdev) == 1 &&
            access("/run/win4wine-plymouth-drm-hold", F_OK) == 0) {
            /* Plymouth is taking over this VT in graphics mode. Letting
             * fbcon restore its text buffer here would put black on screen. */
            return 0;
        }
    }
    return system_ioctl(fd, request, argument);
}
