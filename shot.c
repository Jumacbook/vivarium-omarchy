// Pictures without a screen, for tests, previews and portraits.
#include "host.h"
#include "render_gl.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A context with no window at all. Its walls may come before the first picture.
bool headless(void) {
    static int state;
    if (state) return state > 0;
    state = -1;
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL)) d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL)) { fprintf(stderr, "vivarium: no EGL display\n"); return false; }
    EGLContext c = context(d, EGL_NO_CONFIG_KHR);
    if (c == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c) || !render_setup()) return false;
    state = 1;
    return true;
}

bool save_png(const char *path, unsigned char *px, int w, int h, bool alpha) {
    const size_t n = (size_t)w * (size_t)h;
    if (alpha) {
        // The renderer multiplies colours by their opacity, PNG doesn't.
        for (unsigned char *p = px; p < px + 4 * n; p += 4)
            for (int i = 0; i < 3 && p[3]; i++) p[i] = (unsigned char)((p[i] * 255 + p[3] / 2) / p[3]);
    } else for (size_t i = 0; i < n; i++) memmove(px + 3 * i, px + 4 * i, 3);
    png_image image = {.version = PNG_IMAGE_VERSION, .width = (png_uint_32)w, .height = (png_uint_32)h, .format = alpha ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB};
    // The first row is the bottom one: a negative stride turns the picture over.
    if (png_image_write_to_file(&image, path, 0, px, -(png_int_32)(w * (alpha ? 4 : 3)), NULL)) return true;
    fprintf(stderr, "vivarium: %s: %s\n", path, image.message);
    return false;
}

int viv_shoot(const float *drops, size_t floats, float w, float h, float unit, float margin, float time, float scale, float scene, float mood, float dim, const char *path, size_t path_len) {
    if (!headless()) return 0;
    const int pw = (int)(w * scale), ph = (int)(h * scale);
    const View view = {.w = w, .h = h, .unit = unit, .margin = margin, .time = time, .scale = scale, .scene = scene, .mood = mood, .dim = dim, .own_w = w, .own_h = h};
    render_particles(drops, floats, view);
    unsigned char *px = render_picture(pw, ph, view);
    char *file = strndup(path, path_len);
    const int ok = px && save_png(file, px, pw, ph, scene < 0);
    free(file); free(px);
    return ok;
}
