// Analog Interference (drift-addons transitions-core/analog_interference)
float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

float hash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 hash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float valueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += amp * valueNoise(p);
        p *= 2.02;
        amp *= 0.5;
    }
    return v;
}

// Straight-alpha source-over. Clip layers are transparent outside the clip rect.
vec4 over(vec4 top, vec4 bot) {
    float oa = top.a + bot.a * (1.0 - top.a);
    if (oa <= 0.0001) return vec4(0.0);
    vec3 rgb = (top.rgb * top.a + bot.rgb * bot.a * (1.0 - top.a)) / oa;
    return vec4(rgb, oa);
}

float aspectRatio() { return u_resolution.x / max(u_resolution.y, 1.0); }

const float stretch = 0.5;
const float width = 0.14;
const float noise = 0.6;
const float flash = 0.35;

void main() {
    vec2 uv = v_texCoord;
    float aspect = aspectRatio();
    vec2 d = (uv - 0.5) * vec2(aspect, 1.0);
    float r = length(d);
    vec2 dir = normalize(d + 1e-6);

    // A single blast front expanding past the far corner by p = 1.
    float front = u_progress * (0.5 * sqrt(aspect * aspect + 1.0) + width * 2.0);
    float ring = smoothstep(width, 0.0, abs(r - front));

    vec2 off = dir * ring * stretch * 0.18 / vec2(aspect, 1.0);
    vec4 a = prism_texture(u_fromTexture, uv - off);
    vec4 b = prism_texture(u_toTexture, uv + off * 0.5);

    float m = smoothstep(0.0, width, front - r);
    vec4 c = mix(a, b, clamp(m, 0.0, 1.0));

    float n = hash21(uv * u_resolution + floor(u_progress * 60.0));
    c.rgb = mix(c.rgb, vec3(n), ring * noise);
    c.rgb += vec3(ring * flash);

    gl_FragColor = c;
}
