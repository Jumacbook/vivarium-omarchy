// Pass 2: the scene, the walls, then the field read as the surface of a gel lit from the top left.
// With BAKE, draws only the glass of the walls, once, into two maps that the next frames reuse.
uniform sampler2D fieldA, fieldB, slopes, grains, extras, colorMap, levelMap;
uniform sampler2D walls;     // 1 where it is solid, one texel per cell, from the bottom left
layout(location = 0) out vec4 color;

// hash32 of "Hash without Sine" by David Hoskins, under the MIT licence: https://www.shadertoy.com/view/4djSRW
vec3 hash(vec2 p) {
  vec3 q = fract(p.xyx * vec3(.1031, .1030, .0973));
  q += dot(q, q.yxz + 33.33);
  return fract((q.xxy + q.yzz) * q.zyx);
}
float noise(vec2 p) {
  vec2 i = floor(p), f = p - i;
  f = f * f * (3. - 2. * f);
  return mix(mix(hash(i).x, hash(i + vec2(1, 0)).x, f.x), mix(hash(i + vec2(0, 1)).x, hash(i + 1.).x, f.x), f.y);
}
float clouds(vec2 p) { return noise(p) * .55 + noise(p * 2.1 + 7.) * .3 + noise(p * 4.3 + 19.) * .15; }

// Points of the desktop from its top left corner, then the same from 0 to 1. Exact on a whole scale: a star
// is a few pixels wide and its edges fall on theirs.
vec2 point() { return view.origin + vec2(gl_FragCoord.x / view.scale, view.own.y - gl_FragCoord.y / view.scale); }
#define uv (point() / view.size)

const float ISO = .55;
const vec3 INK = vec3(.043, .047, .055), CREAM = vec3(.97, .95, .91), DUST = vec3(.38, .41, .47), GREEN = vec3(.55, .80, .58);
// Flowers, grazers, hunters, cleaners, anemones, minnows, giants, jellyfish, mimics, fireflies, corals, parasites: skin, flesh, veins.
const vec3 SKIN[12] = vec3[12](
  vec3(.36, .68, .52), vec3(.93, .67, .30), vec3(.88, .30, .25), vec3(.45, .56, .88),
  vec3(.86, .44, .64), vec3(.28, .74, .78), vec3(.62, .42, .85), vec3(.74, .80, .34),
  vec3(.32, .68, .94), vec3(1., .79, .16), vec3(.99, .44, .32), vec3(.82, .31, .69));
const vec3 FLESH[12] = vec3[12](
  vec3(.10, .30, .25), vec3(.50, .25, .07), vec3(.42, .07, .09), vec3(.14, .19, .46),
  vec3(.42, .11, .28), vec3(.05, .30, .37), vec3(.24, .11, .44), vec3(.28, .33, .08),
  vec3(.11, .18, .43), vec3(.70, .27, .03), vec3(.59, .12, .15), vec3(.23, .04, .32));
const vec3 VEIN[12] = vec3[12](
  vec3(.52, .78, .56), vec3(.98, .82, .50), vec3(.98, .53, .38), vec3(.64, .76, .97),
  vec3(.99, .70, .82), vec3(.62, .93, .92), vec3(.82, .68, .98), vec3(.93, .96, .60),
  vec3(.62, .97, .99), vec3(1., .99, .64), vec3(1., .83, .56), vec3(.94, .59, .97));
#define PICK(c, a, b, extra) (c[0] * a.x + c[1] * a.y + c[2] * a.z + c[3] * a.w + c[4] * b.x + c[5] * b.y + c[6] * b.z + c[7] * b.w \
       + c[8] * extra.x + c[9] * extra.y + c[10] * extra.z + c[11] * extra.w)
// Turns the hue by `t` radians.
vec3 spin(vec3 c, float t) {
  vec3 k = vec3(.57735);
  return saturate(c * cos(t) + cross(k, c) * sin(t) + k * dot(k, c) * (1. - cos(t)));
}
// Soft moods fade towards pastel, wild ones saturate and make the hue travel with `t`.
vec3 tone(vec3 c, float mood, float t) {
  float grey = dot(c, vec3(.3, .59, .11)), soft = saturate(1. - mood * 2.), wild = saturate(mood * 2. - 1.);
  c = mix(vec3(grey), c, 1. - .5 * soft + .45 * wild);
  c = mix(c, vec3(.72, .73, .76) * (.35 + grey), .22 * soft);
  return wild > 0. ? spin(saturate(c), wild * t) : c;
}

float stars(vec2 px, float time, float step_, float share) {
  vec2 c = floor(px / step_);
  vec3 h = hash(c + 7.);
  if (h.z > share) return 0.;
  vec2 d = abs(px - floor((c + .1 + .8 * h.xy) * step_) - .5);
  float r = max(h.z < share * .18 ? 1. : .5, .5 / view.scale);     // never thinner than a pixel, or it blinks
  if (max(d.x, d.y) > r) return 0.;
  return (.25 + .75 * hash(c + 91.).x) * (.65 + .35 * sin(time * (.4 + h.x) + h.y * 40.));
}

// The moving net of light under a rippling surface: two sheets of folded waves, bright where both fold.
float web(vec2 p, float t) {
  float a = 0., b = 0.;
  vec2 q = p;
  for (int i = 0; i < 3; i++) {
    float k = float(i);
    q += .55 * vec2(sin(q.y * 1.3 + t + k * 2.1), cos(q.x * 1.2 - t * .8 + k * 1.3));
    a += abs(sin(q.x + k)); b += abs(cos(q.y - k));
  }
  return power(saturate(1.25 - (a + b) / 4.6), 3.);
}

// `px` runs in points from the top left corner of the desktop.
vec3 backdrop(vec2 px) {
  if (view.scene < .5) return INK + stars(px, view.time, 38., .34) * .7 * CREAM;
  if (view.scene < 1.5) {
    vec2 p = px / 420. + vec2(view.time * .0016, 0);
    float a = clouds(p + 3. * clouds(p * .7 + 5.)), b = clouds(p * 1.4 + 31. + 2. * a);
    vec3 col = vec3(.022, .025, .045);
    col += vec3(.27, .13, .36) * smoothstep(.30, .80, a) * a * .9;
    col += vec3(.06, .24, .34) * smoothstep(.35, .80, b) * b * .9;
    col *= 1. - .60 * smoothstep(.45, .80, clouds(p * 2.3 + 60.));     // dark lanes of dust
    col += stars(px + view.time * .9, view.time, 26., .40) * .75 * vec3(.88, .92, 1);
    col += stars(px + view.time * 2.0, view.time, 90., .5) * CREAM;
    return col;
  }
  float deep = uv.y;
  vec3 col = mix(vec3(.035, .20, .26), vec3(.010, .045, .085), smoothstep(0., 1., deep));
  vec2 p = px / 95.;
  col += vec3(.20, .50, .50) * web(p, view.time * .10) * mix(.30, .05, deep);
  // Slanted shafts of light from the surface.
  float ray = noise(vec2((px.x + px.y * .35) / 70., view.time * .05)) * noise(vec2((px.x + px.y * .35) / 23. + 9., view.time * .08));
  col += vec3(.10, .26, .27) * ray * power(1. - deep, 2.) * .9;
  // Bubbles, one now and then in each column.
  for (int k = 0; k < 2; k++) {
    float wide = k == 1 ? 74. : 128.;
    float col_ = floor(px.x / wide);
    vec3 h = hash(vec2(col_, k * 13 + 3));
    float high = view.size.y + 120., up = mod(view.time * (5. + 5. * h.x) + h.y * high * 3., high * 3.);
    float y = view.size.y + 20. - up, r = 1.6 + 3.4 * h.z;
    if (abs(px.y - y) > r + 1.2) continue;  // outside the bubble and its highlight
    vec2 c = vec2((col_ + .3 + .4 * h.z) * wide + 7. * sin(view.time * .35 + h.x * 9. + px.y * .012), y);
    float d = length(px - c);
    col += vec3(.45, .75, .78) * ((1. - smoothstep(0., 1.2, abs(d - r))) * .35 + (1. - smoothstep(0., 1.4, length(px - c + r * .4))) * .4);
  }
  return col;
}

// Smooth value of the walls, by a cubic B-spline made of four bilinear reads.
float solid(vec2 cell) {
  vec2 n = vec2(textureSize(walls, 0));
  vec2 i = floor(cell), f = cell - i;
  vec2 w0 = (1. - f) * (1. - f) * (1. - f) / 6., w1 = (4. - 6. * f * f + 3. * f * f * f) / 6.;
  vec2 w3 = f * f * f / 6., w2 = 1. - w0 - w1 - w3;
  vec2 s0 = w0 + w1, s1 = w2 + w3;
  vec2 p0 = (i - .5 + w1 / s0) / n, p1 = (i + 1.5 + w3 / s1) / n;
  return (textureLod(walls, vec2(p0.x, p0.y), 0.).x * s0.x + textureLod(walls, vec2(p1.x, p0.y), 0.).x * s1.x) * s0.y
       + (textureLod(walls, vec2(p0.x, p1.y), 0.).x * s0.x + textureLod(walls, vec2(p1.x, p1.y), 0.).x * s1.x) * s1.y;
}

// Cuts the plane into facets: a random number for the facet at `p`, and how close `p` is to its edge.
vec2 facet(vec2 p) {
  vec2 i = floor(p), f = p - i;
  float near = 9., next = 9., id = 0.;
  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
    vec2 g = vec2(x, y);
    vec3 h = hash(i + g + 50.);
    float d = length(g + h.xy - f);
    if (d < near) { next = near; near = d; id = h.z; } else next = min(next, d);
  }
  return vec2(id, 1. - smoothstep(.0, .09, next - near));
}

// Use the very same terrain contour for the glass and the skin touching it.
const float WALL_EDGE = .42;

struct Terrain { vec2 world, cell; float level; };
Terrain terrainAt() {
  if (view.cells.x == 0. || view.scene < 0.) return Terrain(vec2(0), vec2(0), 0.);
  float border = view.margin * view.unit;
  vec2 world = vec2(uv.x, 1. - uv.y) * view.size * view.cells / (view.size + 2. * border);
  vec2 cell = world + border * view.cells / (view.size + 2. * border);
  return Terrain(world, cell, solid(cell));
}

// Draws the walls over the background: smoked at night, cut like crystal in space,
// and polished by the sea under water. `w` is how fast the level of the wall changes from pixel to pixel.
// RGB adds the reflected light, alpha multiplies the background.
vec4 glass(Terrain terrain, float w) {
  if (view.cells.x == 0.) return vec4(0, 0, 0, 1);
  vec2 world = terrain.world, cell = terrain.cell;
  vec2 sun = normalize(vec2(-.55, .72));
  float v = terrain.level, shadow = solid(cell + sun * 1.1);
  if (max(v, shadow) < .02) return vec4(0, 0, 0, 1);
  float shade = 1. - .50 * smoothstep(.10, .75, shadow);
  float e = .35;
  vec2 slope = vec2(solid(cell + vec2(e, 0)) - solid(cell - vec2(e, 0)),
                    solid(cell + vec2(0, e)) - solid(cell - vec2(0, e)));
  float side = -dot(slope / max(length(slope), 1e-4), sun);            // 1 on the side of the light, -1 away from it
  float deep = saturate((v - WALL_EDGE) / .40), rim = 1. - smoothstep(.0, .42, deep), lip = smoothstep(.10, .45, deep) * (1. - smoothstep(.45, .95, deep));

  // Wide pieces are rounded: brighter towards the light, darker away from it.
  float bend = solid(cell - sun * 2.6) - solid(cell + sun * 2.6);

  vec3 tint = vec3(.50, .64, .88);
  float fill = .20, shine = 1., bulge = .75;
  if (view.scene > 1.5) {
    float ripple = web(world / 4.2, view.time * .10) + .6 * web(world.yx / 6.1 + 9., view.time * .08);
    tint = vec3(.66, .87, .88);                                        // pale, not to be taken for a creature
    fill = .15 + .62 * ripple * (1. - .5 * uv.y);
    bulge = .30;
  } else {
    bool space = view.scene > .5;
    vec2 cut = facet(world * vec2(.46, .54));
    if (space) tint = mix(vec3(.45, .80, 1.0), vec3(.72, .52, 1.0), smoothstep(.35, .65, clouds(world * .06 + 3.)));
    fill = space ? .13 + .42 * cut.x * cut.x + .20 * cut.y : .13 + .14 * cut.x + .07 * cut.y;
    shine = .75 + .5 * cut.x;
  }
  vec3 halo = tint * .10 * smoothstep(.0, WALL_EDGE, v);
  vec3 pane = tint * fill * (1. + bulge * bend) + tint * .13 * bulge * saturate(bend);
  pane += tint * lip * .24 * saturate(-side) * shine;                  // light that crossed the glass comes out on the far side
  float reflection = rim * shine * (.22 + .62 * saturate(side));
  pane = mix(pane, mix(tint, CREAM, .45), reflection);
  return mix(vec4(halo, shade), vec4(pane, .85 * (1. - reflection)),
             smoothstep(WALL_EDGE - w, WALL_EDGE + w, v));
}

// Stretch noise into short tufts pointing out from the centre of a spinning cleaner.
// Compress radius rather than using the polar angle, so the nap has no seam.
float nap(vec2 p, float pixels) {
  float rr = dot(p, p);
  float radius = sqrt(.8 + rr);
  float scale = power(radius, .65);
  vec2 q = p / scale;
  q += vec2(-q.y, q.x) * (.08 * radius + .025 * noise(p * 1.5));
  float tufts = noise(q * 7.);
  float hairs = noise(q * 19. + 4.);
  float tips = noise(q * 39. - 7.);
  float detail = pixels * scale;
  float pile = mix(tufts, hairs, .72 * smoothstep(16., 40., detail));
  return mix(pile, tips, .52 * smoothstep(43., 85., detail));
}

// The same weights as the pigments blend the finishes when a particle changes hands.
// The patterns use a creature's own coordinates. Suppress small features at wallpaper scale.
vec3 finish(vec3 base, vec3 skin, vec3 vein, float t, vec4 a, vec4 b, vec4 extra, float glow,
            vec2 p, vec3 n, float depth, float pixels, float stable, float pile) {
  vec3 light = normalize(vec3(-.55, .72, .42));
  float facing = saturate(dot(n, light)), spec = saturate(dot(n, normalize(light + vec3(0, 0, 1))));
  float fine = smoothstep(6., 24., pixels) * stable;
  float pattern = smoothstep(3., 12., pixels) * stable;
  float thick = smoothstep(.02, .44, depth);
  float edge = 1. - smoothstep(.0, .17, depth);
  vec3 pale = mix(skin, CREAM, .46);
  float r = length(p);
  vec3 c = base;

  // Flowers: a soft leaf, with fine veins that spread out from its centre.
  if (a.x > .002) {
    float angle = atan(p.y, p.x + 1e-5);
    float ribs = power(saturate(.5 + .5 * cos(10. * angle + .65 * sin(2. * r))), 13.);
    float cells = mix(.5, noise(p * 5.), fine);
    vec3 leaf = mix(base, skin, .20 + .32 * facing) * (.93 + .14 * cells);
    leaf += vein * (.26 * ribs * smoothstep(.45, 1.8, r) * pattern + .24 * exp(-r * r * .6));
    c += a.x * (leaf - base);
  }
  // Grazers: plump amber wax, warm light diffusing through the rounded underside.
  if (a.y > .002) {
    vec3 wax = mix(base, skin, .17 + .17 * facing);
    wax += skin * (.23 * saturate(-dot(n, light)) + .07 * thick);
    wax = mix(wax, pale, .40 * power(spec, 7.));
    c += a.y * (wax - base);
  }
  // Hunters: slightly overlapping bands of polished chitin across the direction of travel.
  if (a.z > .002) {
    float t = p.x + .18 * p.y * p.y + .10 * sin(p.x * 2.);
    float band = .5 + .5 * cos(4.4 * t);
    float relief = smoothstep(4., 14., pixels) * thick * .82 * stable;
    vec3 plate = base * (.86 + relief * (.25 * band - .38 * power(1. - band, 6.)));
    plate += skin * (.14 * facing + relief * .22 * power(band, 8.));
    plate = mix(plate, pale, power(spec, 18.) * .62);
    c += a.z * (plate - base);
  }
  // Cleaners: a dark undercoat and lighter, matte tips that stand out at the rim.
  if (a.w > .002) {
    vec3 fur = mix(base, skin, .19 + .18 * facing);
    fur *= .69 + .44 * pile;
    fur += pale * (.12 * facing + .12 * edge + .19 * smoothstep(.49, .9, pile));
    c += a.w * (fur - base);
  }
  // Anemones: a crown of soft radial fibres with bright tips.
  if (b.x > .002) {
    float angle = atan(p.y, p.x + 1e-5);
    float fibres = .5 + .5 * sin(30. * angle + 1.3 * sin(5. * angle + r * 2.));
    float fringe = smoothstep(1., 3., r);
    vec3 velvet = mix(base, skin, .29 * facing) * (.82 + .18 * fringe);
    velvet += vein * fringe * (.12 + pattern * .32 * fibres * fibres);
    velvet += pale * (.20 * edge + .22 * exp(-4. * (r - .85) * (r - .85)));
    c += b.x * (velvet - base);
  }
  // Minnows: nacre, a bright lateral stripe and a cool glint at glancing angles.
  if (b.y > .002) {
    float flash = .5 + .5 * sin(4.3 * n.y + 2. * p.y + .6 * p.x);
    float line = exp(-12. * p.y * p.y) * stable;
    vec3 pearl = mix(base, skin, .28 + .24 * facing);
    pearl += mix(vec3(.18, .10, .41), vec3(.13, .41, .30), flash) * (.40 + .36 * thick);
    pearl = mix(pearl, CREAM, .42 * line + .28 * power(spec, 6.));
    c += b.y * (pearl - base);
  }
  // Giants: thick, porous stone with broad, subdued reflections.
  if (b.z > .002) {
    float mottling = mix(.5, clouds(p * .64), stable);
    float grit = noise(p * 7.8);
    vec3 basalt = mix(base, skin, .18 + .12 * facing);
    basalt *= .66 + .53 * mottling + .23 * fine * (grit - .5);
    basalt += pale * (.10 * power(facing, 3.) + .06 * edge);
    c += b.z * (basalt - base);
  }
  // Translucent gel. Two slow crossing waves gather light in loose, shifting folds.
  if (b.w > .002) {
    vec2 q = p * 1.06 + .57 * sin(p.yx * 1.22 + vec2(t, -t));
    float wave = sin(q.x + .7 * q.y + t) + .72 * cos(1.47 * q.y - .43 * q.x - .8 * t);
    float fold = exp(-16. * wave * wave) * pattern;
    float bloom = exp(-1.25 * wave * wave) * stable;
    vec3 gel = mix(skin, vein, .13 + .24 * facing) * (.76 + .13 * thick + .09 * wave * stable);
    gel += mix(vein, CREAM, .36) * (.18 * bloom + .24 * fold + .24 * power(spec, 8.));
    c += b.w * (gel - base);
  }

  // Moving patches of opal under a fine, iridescent mantle.
  if (extra.x > .002) {
    float spot = noise(p * .9 + .32 * sin(p.yx + t));
    float stripe = smoothstep(.47, .54, spot);
    vec3 opal = mix(base, mix(vein, skin.zyx, stripe), .14 + .42 * pattern * spot);
    opal += vein * (.26 * edge + .22 * exp(-120. * (spot - .5) * (spot - .5)) * stable);
    c += extra.x * (opal - base);
  }
  // Fireflies have a small luminous core and a translucent amber shell.
  if (extra.y > .002) {
    float core = exp(-.94 * r * r);
    float ring = exp(-22. * (r - 1.18) * (r - 1.18)) * stable;
    vec3 amber = mix(base, skin, .28) * (.79 + .18 * facing);
    amber += vein * (.16 * edge + .10 * ring + .33 * glow);
    amber = mix(amber, mix(vein, CREAM, .56), core * (.65 + .35 * glow));
    c += extra.y * (amber - base);
  }
  // Coral polyps with cream rings and warm ridges.
  if (extra.z > .002) {
    vec2 q = p * .79 + .23 * sin(1.7 * p.yx + .4 * p.xy);
    q.x += .5 * mod(abs(floor(q.y)), 2.);
    float ring = length(fract(q) - .5) + .09 * (noise(p * 2.3) - .5);
    float flutes = .5 + .5 * cos(8. * atan(p.y, p.x + 1e-5) + .4 * r);
    vec3 reef = mix(base, skin, .38 + .24 * flutes);
    reef += vein * (.40 * pattern * exp(-115. * (ring - .28) * (ring - .28)) + .22 * edge);
    c += extra.z * (reef - base);
  }
  // A segmented ribbon with a dark spine and translucent flanks.
  if (extra.w > .002) {
    float ribs = power(.5 + .5 * cos(6. * p.x + abs(p.y) * 2.), 3.);
    vec3 ribbon = mix(base, skin, .26) * (.93 - .40 * exp(-6. * p.y * p.y));
    ribbon += vein * (.32 * ribs * pattern + .18 * edge + .16 * facing);
    c += extra.w * (ribbon - base);
  }
  float gleam = dot(a, vec4(.04, .24, .84, .015)) + dot(b, vec4(.06, .68, .025, 0.));
  float soft = dot(a, vec4(.08, .30, .22, .08)) + dot(b, vec4(.10, .41, .08, 0.));
  c = mix(c, pale, soft * smoothstep(.50, .90, facing));
  return mix(c, CREAM, gleam * smoothstep(.967, .995, spec) * smoothstep(.04, .26, depth));
}

// A band behind the bar, that fades out over half its width beyond.
float shade() {
  vec2 here = point() - view.origin;
  vec4 far = vec4(here, view.own - here) / max(view.bar * 1.5, 1e-3);
  vec4 band = 1. - smoothstep(vec4(2. / 3.), vec4(1), far);
  return view.shade * max(max(band.x, band.y), max(band.z, band.w));
}
// Dim the finished wallpaper. Portraits have a transparent background.
vec4 outputColor(vec3 col) {
  return view.scene < 0. ? vec4(0) : vec4(saturate(col) * (1. - view.dim) * (1. - shade()), 1);
}

vec3 background(Terrain terrain, float wallEdge, vec4 grain) {
  vec3 col = INK;
  if (view.scene >= 0.) {
    col = backdrop(point());
    if (view.cells.x != 0.) {
      vec4 pane = view.cached != 0. ? texelFetch(colorMap, ivec2(gl_FragCoord.xy), 0) : glass(terrain, wallEdge);
      col = col * pane.w + pane.xyz;
    }
    col += GREEN * grain.z * .05;
    col += vec3(1., .69, .16) * min(.42, max(grain.w, 0.) * .085);
    col = mix(col, GREEN, smoothstep(.2, .8, grain.x) * .6);
    col = mix(col, DUST, smoothstep(.2, .8, grain.y) * .5);
  }
  return col;
}

#ifdef BAKE
layout(location = 1) out vec4 level;
void main() {
  Terrain terrain = terrainAt();
  color = glass(terrain, max(fwidth(terrain.level), 1e-4));
  level = vec4(terrain.level, 0, 0, 1);
}
#else
void main() {
  vec2 at = vec2(uv.x, 1. - uv.y);           // the field, like every texture of OpenGL, starts at the bottom
  vec4 a = texture(fieldA, at), b = texture(fieldB, at);
  vec4 extra = texture(extras, at);
  float density = dot(a, vec4(1)) + dot(b, vec4(1)) + dot(extra, vec4(1));
  float pixels = view.unit * view.scale;
  Terrain terrain;
  if (view.cached != 0.) terrain = Terrain(vec2(0), vec2(0), texelFetch(levelMap, ivec2(gl_FragCoord.xy), 0).x);
  else terrain = terrainAt();
  // Taper the gel before computing its silhouette. Tilt the normal along the
  // contact so the lit rim follows the rock, without shifting the skin pattern.
  float water = 1. - smoothstep(.02, WALL_EDGE, terrain.level);
  float f = density * water;
  vec4 grain = texture(grains, at) * water;
  vec4 surface = texture(slopes, at);
  vec2 local = surface.zw / max(density, .001);
  // GLSL only defines derivatives outside branches: take them all before the first one.
  float wallEdge = max(fwidth(terrain.level), 1e-4), edge = max(fwidth(f), 1e-4);
  vec2 slope = surface.xy * water + density * vec2(dFdx(water), dFdy(water)) * pixels;
  float stretch = max(length(dFdx(local)), length(dFdy(local))) * pixels;
  if (density == 0.) { color = outputColor(background(terrain, wallEdge, grain)); return; }

  float inside = smoothstep(ISO - edge, ISO + edge, f);
  // Fade pattern detail where two bodies' coordinate frames overlap.
  float stable = 1. - smoothstep(1.35, 3.5, stretch);
  float wild = saturate(view.mood * 2. - 1.);

  vec4 sa = a * a, sb = b * b, sc = extra * extra;
  float all = max(dot(sa, vec4(1)) + dot(sb, vec4(1)) + dot(sc, vec4(1)), 1e-9);
  sa /= all; sb /= all; sc /= all;
  // Let the tips extend beyond the smooth body without affecting collisions.
  float pile = .5;
  if (sa.w > .002 && f > .05) {
    pile = mix(.5, nap(local, pixels), stable * (.64 + .36 * smoothstep(6., 21., pixels)));
    float fringe = smoothstep(.26, .57, f + (pile - .5) * .29);
    inside = mix(inside, fringe, sa.w * stable);
  }
  vec2 world = at * view.size / view.unit;
  // Keep the natural particle silhouette. Density gives the gel a soft edge.
  float opacity = smoothstep(.37, .73, f) * (.59 + .23 * smoothstep(.62, 2.85, f));
  inside = mix(inside, opacity, sb.w);
  float veil = sc.x * saturate(-grain.w / max(f, .001));
  inside *= 1. - .68 * veil;
  // Even at a steep density gradient, antialiasing must end at the glass.
  inside *= 1. - smoothstep(.32, WALL_EDGE, terrain.level);
  vec3 col = inside < 1. ? background(terrain, wallEdge, grain) : INK;
  // Empty water and loose grains have no pigment or skin.
  if (f == 0. && inside == 0.) { color = outputColor(col); return; }

  float depth = saturate((f - ISO) / 2.2);
  // In wild moods hues drift with the place, the time and the depth in the body.
  float drift = .9 * sin(world.x * .05 + view.time * .035) + .9 * sin(world.y * .06 - view.time * .028);
  vec3 skin = tone(PICK(SKIN, sa, sb, sc), view.mood, drift);
  if (inside < 1.)
    col += skin * (1. - veil) * (1. - sb.w) * (.10 + .16 * wild) * smoothstep(0., ISO, f);
  if (inside > 0.) {
    vec3 flesh = tone(PICK(FLESH, sa, sb, sc), view.mood, drift + 1.5 * depth);
    vec3 vein = tone(PICK(VEIN, sa, sb, sc), view.mood, drift - 1.4);
    vec3 n = normalize(vec3(-slope * (1. - depth) * .95, .12 + 1.5 * depth));
    float under = max(dot(n.xy, normalize(vec2(.55, -.72))), 0.);
    float rim = 1. - smoothstep(.0, .55, depth);
    vec3 body = mix(flesh, skin, saturate(.16 + .70 * rim + .25 * under));
    // The gel swells where it is thick: lit on the side of the light, in shade on the other.
    float swell = dot(slope, normalize(vec2(.55, -.72)));
    body *= 1. + .42 * swell / (1.1 + abs(swell)) * (1. - rim) * (1. - .55 * sb.z);
    body = mix(body, skin, .22 * (1. - rim) * (1. - smoothstep(1.2, 4.2, f - ISO)));
    // Wild bodies are layered like agates.
    if (wild > 0.) body = mix(body, vein, wild * .55 * smoothstep(.2, .9, sin(f * 4.2 - view.time * .06) * .5 + .5) * (1. - rim));
    body = finish(body, skin, vein, view.time * .12, sa, sb, sc, saturate(grain.w * .18), local, n, depth, pixels, stable, pile);
    if (view.scene < 0.) { color = vec4(saturate(body) * inside, inside); return; }
    body = mix(body, col + .09 * vein, veil * .60);
    col = mix(col, body, inside);
  }
  color = outputColor(col);
}
#endif
