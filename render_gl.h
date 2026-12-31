// Draws the particles as liquid with OpenGL ES 3.0, which Intel, AMD, NVIDIA and virtual machines all have.
// Nothing here knows about windows: the caller brings a current context and a framebuffer.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Same layout as in shaders/view.glsl. `w` and `h` are the whole desktop in points, `x`, `y`, `own_w` and `own_h`
// the part of it to draw, from the top left. `shade` darkens the edges that a bar takes. The renderer fills in `cols`, `rows` and `cached`.
typedef struct {
    float w, h, unit, margin, time, scale, scene, mood, cols, rows, dim, cached, x, y, own_w, own_h;
    float left, top, right, bottom, shade, unused[3];
} View;

// The glass of the walls hardly ever changes: one picture of it for each place drawn to.
typedef struct { unsigned color, level, target; int w, h; unsigned walls; View view; } Glass;

bool render_setup(void);                       // false when this GPU can't do it, after saying why
void render_walls(const float *solid, unsigned cols, unsigned rows);   // from the bottom left
void render_particles(const float *drops, size_t floats, View view);   // once for all the screens
void render_liquid(Glass *glass, int w, int h, View view);             // in the window of the context
unsigned char *render_picture(int w, int h, View view);                // RGBA from the bottom left, to free; NULL if it can't
void render_forget_glass(Glass *glass);
void render_release(void);                     // frees what the next frame can rebuild
