#version 440

/* A piece of glass lying on the ground.
 *
 * It is lit and bent the way a thick, clear sheet with a rounded edge is: flat
 * and nearly invisible in the middle, and across the last twenty pixels the
 * picture behind it is pulled inwards, so the rim is seen because of what it
 * does to the scan lines and not because a border was drawn there.
 *
 * It bends the ground only. Glass over another panel shows the ground too, so
 * text underneath never shows through the text on top.
 */
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float clarity;    // 0 frosted, 1 clear
    float bend;       // 0..1
    float radius;
    float bleed;      // how far this item reaches past the glass, for the shadow
    float dark;       // 1 when the ground is white on black
    vec2 area;        // the window
    vec4 box;         // the glass itself, in window coordinates
    vec3 pointer;
};
layout(binding = 1) uniform sampler2D ground;

float sd(vec2 p) {
    vec2 q = abs(p - box.xy - box.zw * 0.5) - box.zw * 0.5 + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

// How much ink there is, whichever way round it is printed.
float inked(vec2 uv, float lod) {
    float c = textureLod(ground, uv, lod).r;
    return mix(1.0 - c, max(0.0, c - 0.04) / 0.96, dark);
}

void main() {
    vec2 p = box.xy - bleed + qt_TexCoord0 * (box.zw + 2.0 * bleed);
    float D = sd(p);
    float px = max(fwidth(D), 0.001);
    float body = clamp(0.5 - D / px, 0.0, 1.0);

    // Shadow, cast a little downwards.
    float shade = 0.085 * exp(-max(sd(p - vec2(0.0, 5.0)), 0.0) / 9.0)
                * smoothstep(0.0, 1.0, (bleed - max(D, 0.0)) / bleed);

    vec2 e = vec2(0.6, 0.0);
    vec2 N = normalize(vec2(sd(p + e.xy) - sd(p - e.xy), sd(p + e.yx) - sd(p - e.yx)) + 1e-5);
    float E = 1.0 - clamp(-D / 20.0, 0.0, 1.0);
    float k = (1.0 - sqrt(max(0.0, 1.0 - E * E))) * bend * 105.0;
    vec2 am = p - pointer.xy, mid = box.xy + box.zw * 0.5;
    float lens = exp(-dot(am, am) / 2600.0) * pointer.z;
    vec2 q = p - N * k - (p - mid) * 0.035 * bend - am * lens * 0.4 * bend;

    float lod = mix(4.6, 0.0, sqrt(clarity)) * (1.0 - 0.8 * E);
    float v = inked(q / area, lod);
    /* Static is loud and thin, the spider is loud and solid. Holding each point
       to what is around it takes the static down to a haze where there is text
       to read, and leaves the spider and the faint scan lines as they were. */
    float around = inked(q / area, 4.0);
    v = mix(min(v, around * 1.2 + 0.06), v, smoothstep(0.35, 0.8, E));
    v = mix(0.4 * (1.0 - exp(-v / 0.4)), v, smoothstep(0.2, 0.7, E));
    v *= mix(min(1.0, mix(0.16, 1.05, clarity)), 1.0, smoothstep(0.0, 0.5, E));

    float L = dot(N, normalize(vec2(-0.6, -0.8)));
    float c = 1.0 - v + 0.10 * E * E * E * v + 0.03;
    float edge = smoothstep(1.3, 0.1, abs(D + 0.6)), hi = smoothstep(1.6, 0.2, abs(D + 2.0));
    c -= E * E * E * 0.07 * (1.0 - L * 0.5);
    c = min(c + hi * (0.25 + 0.75 * pow(abs(L), 3.0)), 1.0);
    c -= edge * mix(0.34, 0.13, L * L);
    c -= edge * 0.55 * exp(-dot(am, am) / 7000.0) * pointer.z;

    c = clamp(c, 0.0, 1.0);
    c = mix(c, 1.0 - 0.93 * c, dark);
    fragColor = vec4(vec3(c) * body, body + shade * (1.0 - body)) * qt_Opacity;
}
