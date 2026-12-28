#version 450
// The vertices glide_vk.c makes, Direct3D 6's transformed ones: the vertex shader of glide_gl.c.
layout(location=0) in vec4 position; // x, y in pixels, z, 1 / w
layout(location=1) in vec4 colour;
layout(location=2) in vec2 texcoord;
layout(location=3) in vec4 lamp;
#ifdef D1_BOUNDS
layout(location=4) in vec4 limits;
#endif
layout(push_constant) uniform Push { vec4 view; } p; // 2 / width, 2 / height, 1 or -1 (upside down)
layout(location=0) out vec4 rgba;
layout(location=1) out vec4 uvw;     // texture coordinates, 0, w
layout(location=2) out vec4 point;
layout(location=3) out vec4 bounds;  // of the triangle's texture coordinates: smallest, largest
void main() {
    float w = 1.0 / position.w;
    // Direct3D has its pixel centres on whole numbers. A little less than 0.5: see glide_gl.c.
    vec2 xy = (position.xy + 0.49) * p.view.xy - 1.0;
    // z is below 0 nearer than w = 64, which OpenGL clamps per pixel and Xenos can't: here -1 to 1 are
    // the depth buffer's 0 to 1, enough for all the game clips at 50, and what is nearer still, the
    // HUD at one depth, is clamped per vertex.
    float z = clamp(position.z * 0.5 + 0.5, 0.0, 1.0);
    gl_Position = vec4(xy.x * w, xy.y * p.view.z * w, z * w, w);
    rgba = colour;
    uvw = vec4(texcoord, 0.0, w);
    point = lamp;
#ifdef D1_BOUNDS
    bounds = limits;
#else
    bounds = vec4(-1024.0, -1024.0, 1024.0, 1024.0);
#endif
}
