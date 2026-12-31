// Pass 1: every particle adds a soft blob to the field. `a`, `b` and `extra` keep the species apart.
// Particle position, offset from its centre, heading and colour transition. See pack in main.blood.
layout(location = 0) in vec2 at;
layout(location = 1) in vec4 pose;       // offset, heading
layout(location = 2) in vec4 change;     // kind, was, ease, signal
out vec4 place;                          // distance to the particle, then the creature's own coordinates
flat out vec4 a, b, extra, more;         // more: plankton, remains, signal, softness
const float SOFT = 1.25;

vec4 shares(vec4 kinds) {
  return vec4(equal(kinds, vec4(change.x))) * change.z + vec4(equal(kinds, vec4(change.y))) * (1. - change.z);
}
void main() {
  vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
  float span = change.w > 0. ? 6.5 : SPAN;
  vec2 p = (at - view.margin + corner * span) * view.unit / view.size;
  gl_Position = vec4(p * 2. - 1., 0., 1.);
  vec2 d = corner * span, dir = pose.zw, delta = pose.xy + d;
  place = vec4(d, dot(delta, dir), dot(delta, vec2(-dir.y, dir.x)));
  a = shares(vec4(1, 2, 3, 4));
  b = shares(vec4(5, 6, 7, 8));
  extra = shares(vec4(9, 10, 11, 12));
  more.xy = shares(vec4(0, 13, -1, -1)).xy;
  more.z = change.w * (change.w > 0. ? extra.y : extra.x);
  more.w = SOFT + .6 * b.z;              // Giants are too sparse to look full otherwise.
}
