#version 450
#extension GL_GOOGLE_include_directive : require
#include "material.glsl"
// Full-screen shadow pass from this frame's scene depth and shadow map.
// Hard shadows compare one depth; positive softness performs a PCSS blocker
// search and a variable-size PCF filter, following the OpenGL soft shadow.
layout(set=0,binding=0) uniform sampler2D scene_depth;
layout(set=0,binding=1) uniform sampler2D shadow_map;
layout(location=0) in vec4 vertex_color; // darkness, softness, light near, light far
layout(location=1) in vec2 uv;
layout(location=0) out vec4 out_color;

// Blocker search needs the raw depth, while the visibility filter must compare
// first and then interpolate: that is what a GL_LINEAR sampler2DShadow does on
// OpenGL. SEARCH_TAPS/FILTER_TAPS keep the PCSS cost near the OpenGL default
// (64/128 Poisson taps) while staying affordable in one full-screen pass.
const int SEARCH_TAPS = 32;
const int FILTER_TAPS = 64;
const float GOLDEN_ANGLE = 2.39996323;
const float SHADOW_PLANE_EPSILON = 0.0001;
const float SHADOW_BLOCKER_PLANARITY = 0.0002;

vec2 disc(int i, int count, float angle) {
    float a = float(i) * GOLDEN_ANGLE + angle;
    float radius = sqrt((float(i) + 0.5) / float(count));
    return vec2(cos(a), sin(a)) * radius;
}

// Interleaved gradient noise rotates the sparse kernels per pixel, turning the
// static Poisson banding of a fixed pattern into low-level noise.
float pixel_angle() {
    vec2 p = gl_FragCoord.xy;
    return 6.2831853 * fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float stored_depth(vec2 coord) {
    if (coord.x < 0.0 || coord.x > 1.0 || coord.y < 0.0 || coord.y > 1.0)
        return 1.0;
    return texture(shadow_map, coord).r;
}

// Raw texel depth: the comparison filter below must blend comparison results,
// not depth values, so it bypasses the linear sampler used by the blocker search.
float texel_depth(ivec2 p) {
    ivec2 size = textureSize(shadow_map, 0);
    if (p.x < 0 || p.y < 0 || p.x >= size.x || p.y >= size.y)
        return 1.0;
    return texelFetch(shadow_map, p, 0).r;
}

// Compare a shadow-map texel against the receiver plane extrapolated to the
// texel center. A tangent plane matches its own depth map without a depth bias,
// so contact creases do not leak light.
float plane_depth(vec3 plane, vec2 slope, ivec2 p) {
    vec2 size = vec2(textureSize(shadow_map, 0));
    vec2 c = (vec2(p) + 0.5) / size;
    return plane.z + slope.x * (c.x - plane.x) + slope.y * (c.y - plane.y);
}

// A texel is a true blocker only if the receiver plane reaches it and the
// local shadow-map plane through the texel reaches back in front of the
// receiver. The second test rejects adjacent geometry at a crease that is closer
// to the light without lying on the receiver's light ray.
bool blocker_axis(ivec2 p, ivec2 step, float zq, float scale, out float slope) {
    float zp1 = texel_depth(p + step), zp2 = texel_depth(p + step * 2);
    float zm1 = texel_depth(p - step), zm2 = texel_depth(p - step * 2);
    float pos_slope = zp1 - zq, neg_slope = zq - zm1;
    // Second difference: a planar surface steps the same on both sides.
    float pos_err = zp1 < 1.0 && zp2 < 1.0 ? abs(pos_slope - (zp2 - zp1)) : 1e30;
    float neg_err = zm1 < 1.0 && zm2 < 1.0 ? abs(neg_slope - (zm1 - zm2)) : 1e30;
    // Use the flatter side; with no planar side the plane is not trusted.
    if (min(pos_err, neg_err) > SHADOW_BLOCKER_PLANARITY)
        return false;
    slope = (pos_err <= neg_err ? pos_slope : neg_slope) * scale;
    return true;
}
bool blocker_covers_receiver(ivec2 p, float zq, vec3 plane, float bias) {
    if (zq >= 1.0)
        return false;
    vec2 size = vec2(textureSize(shadow_map, 0));
    float sx, sy;
    // A facet too small to estimate a reliable plane is left to the receiver test.
    if (!blocker_axis(p, ivec2(1, 0), zq, size.x, sx) ||
        !blocker_axis(p, ivec2(0, 1), zq, size.y, sy))
        return true;
    vec2 q = (vec2(p) + 0.5) / size;
    float zb = zq + sx * (plane.x - q.x) + sy * (plane.y - q.y);
    return zb < plane.z - bias;
}
float compare_texel(ivec2 p, vec3 plane, vec2 slope, float bias) {
    float z = texel_depth(p);
    bool blocker = z < plane_depth(plane, slope, p) - bias &&
                   blocker_covers_receiver(p, z, plane, bias);
    return blocker ? 0.0 : 1.0;
}

// Comparison-then-bilinear filtering of a 2x2 shadow texel quad, matching an
// OpenGL sampler2DShadow tap.
float compare_filtered(vec2 coord, vec3 plane, vec2 slope, float bias) {
    vec2 size = vec2(textureSize(shadow_map, 0));
    vec2 pos = coord * size - 0.5;
    vec2 base = floor(pos);
    vec2 f = pos - base;
    ivec2 p = ivec2(base);
    ivec2 q10 = p + ivec2(1, 0), q01 = p + ivec2(0, 1), q11 = p + ivec2(1, 1);
    float s00 = compare_texel(p, plane, slope, bias);
    float s10 = compare_texel(q10, plane, slope, bias);
    float s01 = compare_texel(q01, plane, slope, bias);
    float s11 = compare_texel(q11, plane, slope, bias);
    return mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);
}

// Hard shadows use four filtered taps at +/-0.75 texel, the same offsets as the
// OpenGL shader, so their edges soften over the same footprint on both backends.
float hard_visibility(vec2 coord, vec3 plane, vec2 slope, float bias) {
    vec2 offset = 0.75 / vec2(textureSize(shadow_map, 0));
    float visibility = 0.0;
    visibility += compare_filtered(coord + vec2(-offset.x, -offset.y), plane, slope, bias);
    visibility += compare_filtered(coord + vec2(offset.x, -offset.y), plane, slope, bias);
    visibility += compare_filtered(coord + vec2(-offset.x, offset.y), plane, slope, bias);
    visibility += compare_filtered(coord + vec2(offset.x, offset.y), plane, slope, bias);
    return visibility * 0.25;
}

float clip_to_eye(float z) {
    float zn = vertex_color.z, zf = vertex_color.w;
    return zf * zn / (zf - z * (zf - zn));
}

vec3 shadow_coord_at(vec2 c, float d) {
    vec4 p = vec4(2.0 * c.x - 1.0, 1.0 - 2.0 * c.y, 2.0 * d - 1.0, 1.0);
    vec4 q = material.shadow * p;
    return abs(q.w) < 1e-8 ? vec3(0.0) : q.xyz / q.w;
}

// Receiver plane slope from same-surface neighbors so that depth
// discontinuities do not corrupt the tangent plane.
vec2 shadow_slope(vec3 coord, float depth, vec2 uv) {
    vec2 inv = 1.0 / vec2(textureSize(scene_depth, 0));
    float tl = uv.x >= inv.x ? texture(scene_depth, uv - vec2(inv.x, 0.0)).r : 1.0;
    float tr = uv.x + inv.x <= 1.0 ? texture(scene_depth, uv + vec2(inv.x, 0.0)).r : 1.0;
    float tb = uv.y >= inv.y ? texture(scene_depth, uv - vec2(0.0, inv.y)).r : 1.0;
    float tt = uv.y + inv.y <= 1.0 ? texture(scene_depth, uv + vec2(0.0, inv.y)).r : 1.0;
    bool left_ok = tl < 1.0, right_ok = tr < 1.0;
    bool bottom_ok = tb < 1.0, top_ok = tt < 1.0;
    float dx = 0.0, dy = 0.0;
    if (left_ok && right_ok)
        dx = abs(tl - depth) <= abs(tr - depth) ? -1.0 : 1.0;
    else if (left_ok) dx = -1.0;
    else if (right_ok) dx = 1.0;
    if (bottom_ok && top_ok)
        dy = abs(tb - depth) <= abs(tt - depth) ? -1.0 : 1.0;
    else if (bottom_ok) dy = -1.0;
    else if (top_ok) dy = 1.0;
    if (dx == 0.0 || dy == 0.0)
        return vec2(0.0);
    float nx = dx < 0.0 ? tl : tr;
    float ny = dy < 0.0 ? tb : tt;
    vec3 cx = shadow_coord_at(uv + vec2(dx * inv.x, 0.0), nx);
    vec3 cy = shadow_coord_at(uv + vec2(0.0, dy * inv.y), ny);
    float dudx = cx.x - coord.x, dvdx = cx.y - coord.y, dzdx = cx.z - coord.z;
    float dudy = cy.x - coord.x, dvdy = cy.y - coord.y, dzdy = cy.z - coord.z;
    float det = dudx * dvdy - dvdx * dudy;
    if (abs(det) <= 1e-12)
        return vec2(0.0);
    return vec2((dzdx * dvdy - dvdx * dzdy) / det, (dudx * dzdy - dzdx * dudy) / det);
}

void main() {
    float depth = texture(scene_depth, uv).r;

    // Reconstruct the camera clip position, including its OpenGL depth range.
    vec4 clip = vec4(2.0 * uv.x - 1.0, 1.0 - 2.0 * uv.y, 2.0 * depth - 1.0, 1.0);
    vec4 q = material.shadow * clip;
    vec3 coord = abs(q.w) < 1e-8 ? vec3(0.0) : q.xyz / q.w;
    if (depth >= 1.0 || abs(q.w) < 1e-8) { // background
        out_color = vec4(0.0);
        return;
    }
    if (coord.x < 0.0 || coord.x > 1.0 || coord.y < 0.0 || coord.y > 1.0 ||
        coord.z <= 0.0 || coord.z >= 1.0) {
        out_color = vec4(0.0);
        return;
    }

    vec3 plane = coord;
    vec2 slope = shadow_slope(coord, depth, uv);
    // A normalized depth step near the far plane maps to many world units, so the
    // light-space depth reconstructed from scene depth can be off by more than the
    // fixed epsilon. Add that bounded error to the bias, keeping it small up close.
    vec4 dzdd = 2.0 * material.shadow[2];
    float sensitivity = abs(dzdd.z * q.w - q.z * dzdd.w) / (q.w * q.w);
    float bias = SHADOW_PLANE_EPSILON + 2.0 * abs(depth) * 6e-8 * sensitivity;
    float darkness = clamp(vertex_color.x, 0.0, 1.0);
    float softness = max(vertex_color.y, 0.0);
    float visibility = 1.0;
    if (softness > 0.0) {
        // Radii below one texel cannot be resolved by the shadow map and only add
        // noise, so PCSS operates on at least one texel.
        float texel = 1.0 / float(textureSize(shadow_map, 0).x);
        float angle = pixel_angle();
        float z_eye = clip_to_eye(coord.z);
        float search = softness * (z_eye - vertex_color.z) / max(z_eye, 1e-6);
        search = max(search, texel);
        float blocker_count = 0.0;
        float blocker_depth = 0.0;
        for (int i = 0; i < SEARCH_TAPS; ++i) {
            vec2 sc = coord.xy + disc(i, SEARCH_TAPS, angle) * search;
            float sample_z = stored_depth(sc);
            float plane_z = plane.z + slope.x * (sc.x - plane.x) + slope.y * (sc.y - plane.y);
            ivec2 bp = ivec2(floor(sc * vec2(textureSize(shadow_map, 0))));
            if (sample_z < plane_z - bias &&
                blocker_covers_receiver(bp, texel_depth(bp), plane, bias)) {
                blocker_depth += sample_z;
                blocker_count += 1.0;
            }
        }
        if (blocker_count > 0.0) {
            float avg_blocker_eye = clip_to_eye(blocker_depth / blocker_count);
            float penumbra = softness * (z_eye - avg_blocker_eye) / max(avg_blocker_eye, 1e-6);
            float filter_radius = max(penumbra * vertex_color.z / max(z_eye, 1e-6), texel);
            float lit = 0.0;
            for (int i = 0; i < FILTER_TAPS; ++i)
                lit += compare_filtered(coord.xy + disc(i, FILTER_TAPS, angle) * filter_radius, plane, slope, bias);
            visibility = lit / float(FILTER_TAPS);
        }
    } else {
        visibility = hard_visibility(coord.xy, plane, slope, bias);
    }

    // Never make shadowed regions completely dark.
    visibility = (1.0 - darkness) + visibility * darkness;
    out_color = vec4(0.0, 0.0, 0.0, 1.0 - visibility);
}
