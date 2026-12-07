// The present pass: the game's picture with the picture adjustments (gfx/switch_renderer.h PictureGrade) and,
// for an sRGB TV format, sRGB encoding, as gfx/gl's present_program()
#version 460
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(binding = 0) uniform sampler2D scan;
layout(std140, binding = 0) uniform Present {
    vec4 grade;    // exposure, contrast, saturation, gamma
    ivec4 encode;  // x: encode as sRGB; y: the picture's image has an sRGB format (sampling decoded it);
                   // z: unused (was FSR 1; the upscaler runs before the HUD since item 7 phase 2)
                   // w: (local) Night mode's strength in percent, 0 off
    vec4 grade2;   // (local) x: vibrance 0..1 (0 off)
};
vec3 srgb_encode(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }
vec4 srgb_encode(vec4 c) { return mix(c * 12.92, 1.055 * pow(c, vec4(1.0 / 2.4)) - 0.055, step(vec4(0.0031308), c)); }

void main() {
    vec3 c = texture(scan, uv).rgb;
    // gfx/gl samples the picture's bytes as stored (GL_SKIP_DECODE_EXT): an sRGB image's decoding is undone
    if (encode.y != 0) c = srgb_encode(clamp(c, 0.0, 1.0));
    c = clamp(c * grade.x, 0.0, 1.0);
    if (encode.x != 0) c = srgb_encode(c);
    if (grade.y != 1.0) c = clamp(mix(c, c * c * (3.0 - 2.0 * c), grade.y - 1.0), 0.0, 1.0);
    if (grade.z != 1.0) {
        float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
        c = clamp(mix(vec3(luma), c, grade.z), 0.0, 1.0);
    }
    // (local, 2026-12-07) vibrance: each colour pushed away from its grey by up to 1 + vibrance times, the more the
    // less saturated it is (max - min channel), and never past 0 or 1 (no clipping, so no hue shift)
    if (grade2.x > 0.0) {
        float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
        float mx = max(c.r, max(c.g, c.b)), mn = min(c.r, min(c.g, c.b));
        float k = 1.0 + grade2.x * (1.0 - (mx - mn));
        if (mx > luma) k = min(k, (1.0 - luma) / (mx - luma));
        if (mn < luma) k = min(k, luma / (luma - mn));
        c = clamp(vec3(luma) + (c - vec3(luma)) * max(k, 1.0), 0.0, 1.0);
    }
    if (grade.w != 1.0) c = pow(c, vec3(grade.w));
    // (local) Night mode: warmer, less blue (at 100%: green 67%, blue 28%; 1.5x the first version's cut)
    if (encode.w != 0) c *= mix(vec3(1.0), vec3(1.0, 0.67, 0.28), float(encode.w) / 100.0);
    color = vec4(c, 1.0);
}
