#version 440

/* A picture with round corners. What is clipped in Qt Quick is clipped square,
 * and a film goes to the corners of a window that has round ones. */
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius;     // in logical pixels
    vec2 size;
};
layout(binding = 1) uniform sampler2D source;

void main() {
    vec2 d = abs(qt_TexCoord0 * size - size * 0.5) - size * 0.5 + radius;
    float out_ = length(max(d, 0.0)) - radius;
    fragColor = vec4(texture(source, qt_TexCoord0).rgb, 1.0) * (1.0 - smoothstep(-0.7, 0.7, out_)) * qt_Opacity;
}
