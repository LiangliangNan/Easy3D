#version 450
// Instanced splat quad. Reads the sorted key/index list and projected splat
// array, both owned persistently by the splat cloud.
struct Projected { vec4 center_op; vec4 axis1_vis; vec4 axis2; vec4 color; };
struct KeyId { uint key; uint index; };
layout(std430,set=0,binding=3) readonly buffer Keys { KeyId keys[]; };
layout(std430,set=0,binding=2) readonly buffer ProjectedBuffer { Projected projected[]; };
layout(push_constant) uniform Draw { vec4 tint; vec4 dims; } pc;
layout(location=0) out vec2 local;
layout(location=1) out vec4 color;
void main() {
    KeyId entry = keys[gl_InstanceIndex];
    if (entry.key == 0xFFFFFFFFu) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        local = vec2(0.0);
        color = vec4(0.0);
        return;
    }
    Projected p = projected[entry.index];
    if (p.axis1_vis.z < 0.5) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        local = vec2(0.0);
        color = vec4(0.0);
        return;
    }
    vec2 corner = vec2((gl_VertexIndex & 1u) == 0u ? -1.0 : 1.0,
                       (gl_VertexIndex & 2u) == 0u ? -1.0 : 1.0);
    vec2 pixel = p.center_op.xy + corner.x * p.axis1_vis.xy + corner.y * p.axis2.xy;
    float width = pc.dims.x, height = pc.dims.y;
    float clip_x = 2.0 * pixel.x / width - 1.0;
    // CPU pixel y is top-down; Vulkan NDC y is down, matching overlay.vert's Y flip.
    float clip_y = 2.0 * pixel.y / height - 1.0;
    gl_Position = vec4(clip_x, clip_y, 0.5 * (p.center_op.z + 1.0), 1.0);
    local = corner;
    color = vec4(p.color.rgb * pc.tint.rgb, p.center_op.w * pc.tint.a);
}
