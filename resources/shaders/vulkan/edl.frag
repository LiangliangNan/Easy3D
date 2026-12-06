#version 450
// Eye-dome lighting from this frame's scene depth, in one full-screen pass.
// Empty space is ignored, so a point cloud is not outlined point by point, and depths
// are compared logarithmically so the shading does not depend on the scene size.
layout(set=0,binding=0) uniform sampler2D scene_depth;
layout(location=0) in vec4 vertex_color; // near plane, far plane, sampling radius, strength
layout(location=1) in vec2 uv;
layout(location=0) out vec4 out_color;

// Camera-space distance of a depth sample. The depth buffer clears to 1.0, so 1.0 means there is no geometry.
float eye_distance(float z, float near_plane, float far_plane) {
    float ndc = (z - 0.5) * 2.0;
    return -2.0 * far_plane * near_plane /
           ((far_plane - near_plane) * (ndc - (far_plane + near_plane) / (far_plane - near_plane)));
}

// Samples that hold the value the device clears the scene depth to carry no geometry: every draw
// is depth-tested with LESS against the cleared buffer, so a drawn surface is always strictly
// nearer and a surface placed on the far plane is clipped and never reaches this pass. A surface
// can only hold the clear value through an explicit depth-range remap, whose far end is then
// treated as empty space just like the cleared background. The device supplies the value it
// actually clears to, so this test cannot drift from the depth buffer.
layout(constant_id=0) const float empty_depth = 1.0;

const float RESPONSE_GAIN = 300.0;  // the reference EDL gain, so a surface slope stays readable
const float MAX_DARKENING = 0.5;    // upper bound, so no depth step can shade a pixel to black

void main() {
    // The sampling radius is in pixels; a little wider than the reference's 1.4 px so a depth
    // step is shaded over a few pixels instead of one.
    float near_plane = vertex_color.x, far_plane = vertex_color.y;
    float tap_radius = vertex_color.z, strength = vertex_color.w;
    vec2 texel = tap_radius / vec2(textureSize(scene_depth, 0));
    float z = texture(scene_depth, uv).r;
    if (z >= empty_depth) {
        out_color = vec4(0.0, 0.0, 0.0, 0.0);   // no geometry here, so the background is never shaded
        return;
    }
    float d = eye_distance(z, near_plane, far_plane);
    float total = 0.0;
    for (int c = 0; c < 8; ++c) {
        float a = 6.28318530718 * float(c) / 8.0;
        vec2 n = vec2(cos(a), sin(a));
        float zj = texture(scene_depth, uv + texel * n).r;
        if (zj >= empty_depth)
            continue;                   // empty space is not a depth discontinuity (e.g. between sparse points)
        // logarithmic depth ratio: it does not depend on the scene size, so shading survives zooming
        total += max(0.0, log2(eye_distance(zj, near_plane, far_plane) / d));
    }
    // Mean over the eight taps, as in the reference implementation: taps without geometry keep
    // their zero, so gaps inside a sparse cloud only lighten their neighborhood. The response
    // saturates instead of reaching 1, so a steep depth step and the rim of a point sprite stay
    // dark blue rather than black, while a gentle surface slope is still clearly shaded.
    float lum = 1.0 - MAX_DARKENING * (1.0 - exp(-RESPONSE_GAIN * strength * total / 8.0));
    out_color = vec4(0.0, 0.0, 0.0, 1.0 - lum);
}
