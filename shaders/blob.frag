// `slope` holds the exact slope of the sum of all species and the weighted local coordinates, and `grains`
// the plankton and the remains, much smaller.
in vec4 place;
flat in vec4 a, b, extra, more;
layout(location = 0) out vec4 fieldA;
layout(location = 1) out vec4 fieldB;
layout(location = 2) out vec4 slope;
layout(location = 3) out vec4 grains;
layout(location = 4) out vec4 fieldExtra;

void main() {
  vec2 d = place.xy;
  float r2 = dot(d, d), g = exp(-r2 / more.w);
  float all = dot(a, vec4(1)) + dot(b, vec4(1)) + dot(extra, vec4(1));
  // Only the light reaches beyond the ordinary particle quad. The fourth
  // grain channel carries a halo, or the density of a veiled mantle.
  float light = more.z > 0. ? more.z * exp(-r2 / 7.) : more.z * g;
  if (max(abs(d.x), abs(d.y)) > SPAN) g = 0.;
  fieldA = a * g;
  fieldB = b * g;
  slope = vec4(d * g * (-2. / more.w) * all, place.zw * g * all);
  grains = vec4(more.xy * exp(-r2 / .11), more.x * exp(-r2 / 1.1), light);
  fieldExtra = extra * g;
}
