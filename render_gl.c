// The same two passes as host_mac.m on macOS: the particles add up in five textures, then one triangle reads
// them as the surface of a gel. The shaders follow shader.metal.inc line by line.
#include "render_gl.h"
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char VIEW[] = {
#embed "shaders/view.glsl"
    , 0};
static const char BLOB_VERT[] = {
#embed "shaders/blob.vert"
    , 0};
static const char BLOB_FRAG[] = {
#embed "shaders/blob.frag"
    , 0};
static const char FULL_VERT[] = {
#embed "shaders/full.vert"
    , 0};
static const char GEL_FRAG[] = {
#embed "shaders/gel.frag"
    , 0};

enum { FIELDS = 5, PARTICLE_FLOATS = 10 };
enum { WALLS = FIELDS, COLOR_MAP, LEVEL_MAP };           // texture units, after the fields

static GLuint blobs, liquid, bake;
static GLuint fields[FIELDS], canvas;   // eight species, slope, loose grains and light, four more species
static int fields_w, fields_h;
static GLuint walls;                    // 1 where it is solid, one texel per cell
static unsigned walls_cols, walls_rows, walls_version;   // no version while nothing is solid
static GLuint quads, drops, triangle, view_block;

static GLuint shader(GLenum kind, const char *define, const char *source) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 4, (const char *[]){"#version 300 es\n", define, VIEW, source}, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok) return s;
    char log[2048];
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    fprintf(stderr, "vivarium: shader: %s\n", log);
    return 0;
}

static GLuint program(const char *vertex, const char *define, const char *fragment) {
    GLuint v = shader(GL_VERTEX_SHADER, define, vertex), f = shader(GL_FRAGMENT_SHADER, define, fragment);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "vivarium: program: %s\n", log);
        return 0;
    }
    glUniformBlockBinding(p, glGetUniformBlockIndex(p, "View"), 0);
    static const char *const names[] = {"fieldA", "fieldB", "slopes", "grains", "extras", "walls", "colorMap", "levelMap"};
    glUseProgram(p);
    for (int i = 0; i < (int)(sizeof names / sizeof *names); i++) glUniform1i(glGetUniformLocation(p, names[i]), i);
    return p;
}

static bool has(const char *extension) {
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++) if (!strcmp((const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i), extension)) return true;
    return false;
}

bool render_setup(void) {
    GLint most = 0;
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);
    if (most < FIELDS || !has("GL_EXT_color_buffer_float")) {
        fprintf(stderr, "vivarium: %s can't draw into %d textures of decimal numbers\n", glGetString(GL_RENDERER), FIELDS);
        return false;
    }
    blobs = program(BLOB_VERT, "", BLOB_FRAG);
    liquid = program(FULL_VERT, "", GEL_FRAG);
    bake = program(FULL_VERT, "#define BAKE\n", GEL_FRAG);
    if (!blobs || !liquid || !bake) return false;

    glGenFramebuffers(1, &canvas);
    glGenVertexArrays(1, &triangle);
    glGenVertexArrays(1, &quads);
    glGenBuffers(1, &drops);
    glGenBuffers(1, &view_block);
    glBindVertexArray(quads);
    glBindBuffer(GL_ARRAY_BUFFER, drops);
    // Position, then offset and heading, then kind, was, ease and signal: see pack in main.blood.
    static const struct { int size, start; } parts[] = {{2, 0}, {4, 2}, {4, 6}};
    for (GLuint i = 0; i < 3; i++) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, parts[i].size, GL_FLOAT, GL_FALSE, PARTICLE_FLOATS * sizeof(float), (void *)((size_t)parts[i].start * sizeof(float)));
        glVertexAttribDivisor(i, 1);
    }
    glDisable(GL_DITHER);
    return glGetError() == GL_NO_ERROR;
}

static GLuint texture(GLenum format, int w, int h, GLint filter, GLint wrap) {
    GLuint t;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0 + LEVEL_MAP);      // a unit that only the last pass reads, after setting it itself
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    if (format) glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
    return t;
}

static void bind(int unit, GLuint t) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    glBindTexture(GL_TEXTURE_2D, t);
}

// Makes `target` draw into these textures.
static bool attach(GLuint target, const GLuint *textures, int n) {
    GLenum buffers[FIELDS];
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    for (int i = 0; i < n; i++) {
        buffers[i] = GL_COLOR_ATTACHMENT0 + (GLenum)i;
        glFramebufferTexture2D(GL_FRAMEBUFFER, buffers[i], GL_TEXTURE_2D, textures[i], 0);
    }
    glDrawBuffers(n, buffers);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static void send(View v) {
    glBindBuffer(GL_UNIFORM_BUFFER, view_block);
    glBufferData(GL_UNIFORM_BUFFER, sizeof v, &v, GL_STREAM_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, view_block);
}

void render_walls(const float *solid, unsigned cols, unsigned rows) {
    static unsigned versions;
    if (!walls) walls = texture(0, 0, 0, GL_LINEAR, GL_REPEAT);
    bind(WALLS, walls);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, (GLsizei)cols, (GLsizei)rows, 0, GL_RED, GL_FLOAT, solid);
    walls_version = 0;
    for (size_t i = 0; i < (size_t)cols * rows; i++) if (solid[i] > .1f) { walls_version = ++versions; break; }
    walls_cols = cols; walls_rows = rows;
}

void render_particles(const float *floats, size_t n, View view) {
    // 5 texels per world unit are enough: a blob is about 5 units wide, a grain about 1.
    int w = (int)ceilf(view.w / view.unit * 5), h = (int)ceilf(view.h / view.unit * 5);
    if (!fields[0] || fields_w != w || fields_h != h) {
        glDeleteTextures(FIELDS, fields);
        for (int i = 0; i < FIELDS; i++) fields[i] = texture(GL_RGBA16F, w, h, GL_LINEAR, GL_CLAMP_TO_EDGE);
        if (!attach(canvas, fields, FIELDS)) fprintf(stderr, "vivarium: no %dx%d canvas\n", w, h);
        fields_w = w; fields_h = h;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, canvas);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!n) return;
    send(view);
    glBindBuffer(GL_ARRAY_BUFFER, drops);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof *floats), floats, GL_STREAM_DRAW);
    glUseProgram(blobs);
    glBindVertexArray(quads);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)(n / PARTICLE_FLOATS));
    glDisable(GL_BLEND);
}

void render_forget_glass(Glass *g) {
    glDeleteTextures(2, (GLuint[]){g->color, g->level});
    glDeleteFramebuffers(1, &g->target);
    *g = (Glass){0};
}

// The glass is static at night and in space. Cache its contribution and
// transmission separately so moving clouds and stars still shine through.
static bool prepare_glass(Glass *g, int w, int h, View v) {
    if (!walls_version || v.scene < 0 || v.scene > 1) {
        if (g->target) render_forget_glass(g);
        return false;
    }
    if (g->target && (g->w != w || g->h != h)) render_forget_glass(g);
    if (!g->target) {
        g->color = texture(GL_RGBA16F, w, h, GL_NEAREST, GL_CLAMP_TO_EDGE);
        g->level = texture(GL_R32F, w, h, GL_NEAREST, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &g->target);
        if (!attach(g->target, (GLuint[]){g->color, g->level}, 2)) { render_forget_glass(g); return false; }
        g->w = w; g->h = h;
    }
    // Everything the glass depends on, with its walls. It reads nothing else of the view.
    View key = {.w = v.w, .h = v.h, .unit = v.unit, .margin = v.margin, .scale = v.scale, .scene = v.scene, .x = v.x, .y = v.y, .own_w = v.own_w, .own_h = v.own_h};
    if (g->walls == walls_version && !memcmp(&g->view, &key, sizeof key)) return true;
    glBindFramebuffer(GL_FRAMEBUFFER, g->target);
    glViewport(0, 0, w, h);
    glUseProgram(bake);
    glBindVertexArray(triangle);
    bind(WALLS, walls);
    send(v);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    g->view = key;
    g->walls = walls_version;
    return true;
}

static void draw(Glass *g, GLuint target, int w, int h, View v) {
    if (walls_version) { v.cols = (float)walls_cols; v.rows = (float)walls_rows; }
    v.cached = prepare_glass(g, w, h, v);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    // A context born without a window draws nowhere until told: NVIDIA takes this rule at its word.
    if (!target) glDrawBuffers(1, (GLenum[]){GL_BACK});
    glViewport(0, 0, w, h);
    glUseProgram(liquid);
    glBindVertexArray(triangle);
    for (int i = 0; i < FIELDS; i++) bind(i, fields[i]);
    bind(WALLS, walls);
    bind(COLOR_MAP, g->color);
    bind(LEVEL_MAP, g->level);
    send(v);
    // In strips, so that a small GPU can draw the windows in between: this pass is by far the longest.
    glEnable(GL_SCISSOR_TEST);
    for (int y = 0; y < h; y += 160) { glScissor(0, y, w, 160); glDrawArrays(GL_TRIANGLES, 0, 3); }
    glDisable(GL_SCISSOR_TEST);
}

void render_liquid(Glass *g, int w, int h, View v) { draw(g, 0, w, h, v); }

unsigned char *render_picture(int w, int h, View v) {
    glGetError();                          // an older mistake is not about this picture
    GLuint buffer, target;
    glGenRenderbuffers(1, &buffer);
    glBindRenderbuffer(GL_RENDERBUFFER, buffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, buffer);
    Glass glass = {0};
    draw(&glass, target, w, h, v);
    unsigned char *pixels = malloc((size_t)w * (size_t)h * 4);
    if (pixels) glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    render_forget_glass(&glass);
    glDeleteFramebuffers(1, &target);
    glDeleteRenderbuffers(1, &buffer);
    if (glGetError() == GL_NO_ERROR) return pixels;
    free(pixels);
    return NULL;
}

// Deleted textures keep their memory as long as something holds them: the canvas, unless it is bound just then, and
// what the driver prepared for the last picture, until it draws another one.
void render_release(void) {
    glBindFramebuffer(GL_FRAMEBUFFER, canvas);
    glDeleteTextures(FIELDS, fields);
    memset(fields, 0, sizeof fields);
    glBindBuffer(GL_ARRAY_BUFFER, drops);
    glBufferData(GL_ARRAY_BUFFER, 0, NULL, GL_STREAM_DRAW);
    free(render_picture(1, 1, (View){.w = 1, .h = 1, .unit = 1, .scale = 1, .scene = 2, .own_w = 1, .own_h = 1}));
}
