#version 440

/* The desktop's ground: a white television signal with the spider in it.
 *
 * `scene` is the spider and the specks around it, black on white. Everything
 * else is made here. Scan lines run across the whole screen and bend round
 * whatever is dark in the scene, which is what makes the spider look like it is
 * in the signal rather than on top of it.
 */
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float t;          // seconds
    float tex;        // how strong the lines are, 0..1
    float grain;      // how much static, 0..1
    float dissolve;   // 0 the spider is whole, 1 it is gone
    float dark;       // 1 prints white on black instead
    vec2 area;        // the window, in logical pixels
    vec3 pointer;     // x, y, and how present it is
    vec3 ring;        // x, y of the last click, and its age in seconds
};
layout(binding = 1) uniform sampler2D scene;

float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }

// Everything the pointer does to the signal: a lens under it, a ripple on click.
vec2 push(vec2 p) {
    vec2 a = p - pointer.xy, b = p - ring.xy;
    float l = length(b), w = l - ring.z * 520.0;
    return a * exp(-dot(a, a) / 5200.0) * 0.22 * pointer.z
         + b / max(l, 1.0) * exp(-w * w / 900.0) * 16.0 * exp(-ring.z * 3.2);
}

float ink(vec2 p) {
    float l = floor(p.y / 3.0), k = floor(t * 9.0);
    float band = smoothstep(0.96, 1.0, sin(p.y * 0.011 - t * 0.9));
    p.x += (hash(vec2(l, k)) - 0.5) * tex * (1.2 + band * 18.0);
    p.x += (hash(vec2(l, 3.0)) - 0.5) * dissolve * dissolve * area.x * 0.5;
    float v = 1.0 - textureLod(scene, p / area, 0.0).r;
    if (dissolve > 0.001)
        v *= step(dissolve * 1.08 - 0.04, hash(floor(p / vec2(5.0, 3.0)) + 7.0));
    float s = fract(p.y / 3.0);
    return v * (1.0 - tex * 0.95 * smoothstep(0.45, 0.6, s) * smoothstep(1.02, 0.9, s));
}

float signal(vec2 p) {
    p -= push(p);
    float f = floor(t * 18.0), l = floor(p.y / 2.0);
    float near = 1.0 - textureLod(scene, p / area, 5.6).r;
    float y = p.y + near * 26.0 * sin(p.x * 0.02 + t * 1.3) - near * 20.0
            + sin(p.x * 0.0035 + t * 0.35) * 5.0;
    float per = 5.0, d = abs(fract(y / per) - 0.5) * per;
    float wave = 0.5 + 0.5 * sin(p.y * 0.009 - t * 0.45 + sin(p.x * 0.003 + t * 0.2));
    float ln = smoothstep(0.95, 0.35, d) * (0.05 + 0.13 * wave + near * 0.5);
    ln *= 0.7 + 0.3 * hash(vec2(floor(p.x / 3.0) + f, floor(y / per)));
    float b1 = smoothstep(0.90, 1.0, sin(p.y * 0.0075 - t * 0.55));
    float b2 = smoothstep(0.975, 1.0, sin(p.y * 0.019 + t * 0.8 + 1.7));
    float band = b1 * 0.55 + b2 * 0.8;
    float run = hash(vec2(floor((p.x + hash(vec2(l, f)) * 90.0) / (3.0 + 22.0 * hash(vec2(l, 2.0)))), l + f * 1.3));
    float snow = step(1.0 - 0.24 * band, run) * (0.18 + 0.34 * hash(p + f));
    float gr = pow(hash(floor(p * 1.4) + f * 1.7), 7.0) * (0.05 + 0.26 * wave);
    return ln * (0.35 + tex) + (snow * 0.9 + gr) * grain * 2.0;
}

void main() {
    vec2 p = qt_TexCoord0 * area;
    float s = tex > 0.0 ? min(1.0, signal(p)) : 0.0;
    float edge = 1.0 - 0.035 * smoothstep(0.3, 0.9, length(qt_TexCoord0 - 0.5));
    // The same ink either way. White on black looks louder, so there is less of it.
    s *= 1.0 - 0.3 * dark;
    float paper = (1.0 - s) * (1.0 - ink(p) * (1.0 - 0.35 * s));
    fragColor = vec4(vec3(mix(edge * paper, 1.0 - 0.96 * paper, dark)), 1.0) * qt_Opacity;
}
