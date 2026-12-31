// Shared by every shader, after the #version line that render_gl.c adds.
// Ported from shader.metal.inc: same names, same order, so that a change there is easy to bring here.
precision highp float;
precision highp int;
precision highp sampler2D;

// Same layout as `View` in render_gl.h. `scene` is -1 for a cutout, 0 for night, 1 for space, 2 for water.
// `mood` goes from soft (0) through usual (.5) to psychedelic (1). `cells` is the size of the grid of walls,
// 0 when there are none. `size` is the whole desktop, `origin` and `own` the part of it that this screen shows.
// `bar` is what a bar takes of the left, top, right and bottom edges, and `shade` how dark it is behind.
layout(std140) uniform View {
  vec2 size; float unit, margin, time, scale, scene, mood; vec2 cells; float dim, cached; vec2 origin, own; vec4 bar; float shade;
} view;

#define saturate(x) clamp(x, 0., 1.)
// A base a hair below zero gives NaN on some GPUs.
#define power(x, y) pow(max(x, 0.), y)
// How far a particle reaches, in radii.
const float SPAN = 2.7;
