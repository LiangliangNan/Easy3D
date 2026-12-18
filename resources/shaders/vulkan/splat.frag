#version 450
layout(location=0) in vec2 local;
layout(location=1) in vec4 color;
layout(location=0) out vec4 out_color;
void main() {
    float r2 = dot(local, local);
    if (r2 >= 1.0) discard;
    const float edge = 0.0111089965; // exp(-4.5)
    float alpha = (exp(-4.5 * r2) - edge) / (1.0 - edge);
    alpha = clamp(alpha, 0.0, 1.0);
    out_color = vec4(color.rgb, color.a * alpha);
}
