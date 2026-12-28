#version 450
// Marks the pixels to count in a frame's alpha, which nothing else writes (gpu_vk.c).
layout(location=0) in vec4 rgba;
layout(location=1) in vec4 uvw;
layout(location=2) in vec4 point;
layout(location=3) in vec4 bounds;
layout(location=0) out vec4 result;
void main() {
    result = vec4(0.0, 0.0, 0.0, 1.0 + min(rgba.a, 0.0) + min(uvw.w, 0.0) + min(point.w, 0.0) + min(bounds.z + 4096.0, 0.0));
}
