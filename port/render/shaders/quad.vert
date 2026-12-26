#version 450
// A part of a picture over the viewport. After the Driver 2 port.
layout(location=0) in vec4 position;
layout(push_constant) uniform Push { vec4 source; } p; // x, y, width, height, from 0 to 1
layout(location=0) out vec2 uv;
void main() {
    gl_Position = vec4(position.xy * 2.0 - 1.0, 0.0, 1.0);
    uv = p.source.xy + position.xy * p.source.zw;
}
