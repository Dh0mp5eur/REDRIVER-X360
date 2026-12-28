#version 450
// The pixel shader of glide_gl.c, its choices made when it is built: D1_MODE 0 the colour, 1 the
// texture times it, 2 the colour squared with the texture's alpha; D1_TEST the alpha test; D1_FOG;
// D1_LAMPS the light of the lamps at each pixel; D1_FADE the
// transparency far polygons go out with; D1_BOUNDS for several samples a pixel.
// No operation on bits, and gl_FragCoord only for x and y: Xenos and xost have no more.
#if D1_MODE > 0
layout(set=0,binding=0) uniform sampler2D image;
#endif
#if D1_FOG
layout(set=1,binding=0) uniform Fog { vec4 table[64]; } fog; // an entry and the next
#endif
#if D1_LAMPS
layout(set=1,binding=1) uniform Lamps { vec4 position[20]; vec4 colour[20]; } lamps;
#endif
layout(push_constant) uniform Push {
    layout(offset=16) vec4 fogColour; // the scale of w in w
    vec4 fade;                        // the scale of w, start, 1 / range, 1 if the colour is what is blended
    float alphaRef;
    float solid;                      // 1: nothing else is blended, the alpha is the fade
    layout(offset=64) int lampCount;
} p;
layout(location=0) in vec4 rgba;
layout(location=1) in vec4 uvw;
// Every variant reads them all, or the registers of the draw before are written over (ctr360).
layout(location=2) in vec4 point;
#if D1_BOUNDS
layout(location=3) in vec4 bounds; // of the triangle's texture coordinates: smallest, largest
#endif
layout(location=0) out vec4 result;
void main() {
    float unused = min(point.w, 0.0) + min(uvw.w, 0.0);
#if D1_BOUNDS
    unused += min(bounds.z + 4096.0, 0.0);
#endif
    vec4 diffuse = vec4(rgba.rgb, rgba.a + unused);
#if D1_LAMPS
    // u: d^2 / r^2 up to 1; the falloff of OPENDRIVER_SMOOTH_LAMPS, or a straight one (dr_globals.h)
    vec3 light = vec3(0.0);
    for (int i = 0; i < p.lampCount; i++) {
        vec3 d = lamps.position[i].xyz - point.xyz;
        float x = min(dot(d, d) * lamps.position[i].w, 1.0);
#if D1_SMOOTH_LAMPS
        float y = 1.0 - x * x;
        x = y * y / (1.0 + LAMP_INV_SQUARE * x);
#else
        x = 1.0 - x;
#endif
        light += x * lamps.colour[i].rgb;
    }
    diffuse.rgb = min(diffuse.rgb + light * point.w, vec3(1.0));
#endif
#if D1_MODE == 0
    vec4 c = diffuse;
#else
#if D1_BOUNDS
    // The pixel's middle may be outside of the triangle that covers a part of it, and there is another
    // texture of the page: all that the pixel takes, as wide as it is far, stays within the triangle's.
    vec2 size = bounds.zw - bounds.xy;
    vec2 inset = min(0.65 * fwidth(uvw.xy), 0.5 * size);
    vec4 texel = texture(image, clamp(uvw.xy, bounds.xy + inset, bounds.zw - inset));
#else
    vec4 texel = texture(image, uvw.xy);
#endif
#if D1_MODE == 1
    vec4 c = vec4(texel.rgb * diffuse.rgb, texel.a);
#else
    vec4 c = vec4(diffuse.rgb * diffuse.rgb, texel.a);
#endif
#endif
    float drop = -1.0;
#if D1_TEST
    // The edge of what is cut out goes over a pixel instead of along whole ones, when nothing else is
    // blended. The game's alpha is 1 where nothing is.
    float edge = c.a - p.alphaRef / 255.0;
#if D1_BOUNDS
    // At most 0.96: the console may give any slope where two triangles meet, and drew empty pixels there,
    // a line across the palms (seen in the Driver 2 port too).
    float cover = clamp(0.5 - edge / clamp(fwidth(c.a), 0.004, 0.96), 0.0, 1.0);
#else
    float cover = clamp(0.5 - edge / max(fwidth(c.a), 0.004), 0.0, 1.0);
#endif
    drop = max(drop, p.solid > 0.0 ? 0.2 - cover : edge);
#endif
#if D1_FADE
    float there = clamp(1.0 - (p.fade.x * uvw.w - p.fade.y) * p.fade.z, 0.0, 1.0);
    drop = max(drop, 0.004 - there);
#endif
#if D1_TEST || D1_FADE
    if (drop >= 0.0) discard;
#endif
#if D1_FOG
    // The inverse of guFogTableIndexToW, between the entries as well: four to each power of two
    float w = max(p.fogColour.w * uvw.w, 1.0);
    float k = floor(log2(w));
    float at = clamp(4.0 * k + 8.0 - exp2(3.0 + k) / w, 0.0, 63.0);
    vec4 entry = fog.table[int(at)];
    c.rgb = mix(c.rgb, p.fogColour.rgb, mix(entry.x, entry.y, fract(at)));
#endif
#if D1_FADE
    c = vec4(c.rgb * max(there, 1.0 - p.fade.w), max(c.a, p.solid) * there);
#elif D1_TEST
    c.a = max(c.a, p.solid);
#endif
#if D1_TEST
    c.a *= mix(1.0, cover, p.solid);
#endif
    result = c;
}
