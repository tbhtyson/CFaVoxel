#version 450
// Fragment READ-ONLY storage buffers live in set 2 (not set 1 like compute!).
layout(set = 2, binding = 0) readonly buffer ColorBuf { vec4 c; } cb;
layout(location = 0) out vec4 out_color;

void main() {
    out_color = cb.c;   // color produced by the compute shader this frame
}
