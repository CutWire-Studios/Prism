// Lens Flare Wipe (drift-addons transitions-core/lens_flare_wipe)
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

const float intensity = 1.4;
const float width = 0.3;
const float distort = 0.5;
const float softness = 0.08;
const vec3 flareColor = vec3(0.623529, 0.815686, 1.000000);

void main() {
    vec2 uv = v_texCoord;

    // The streak starts and ends off-frame so it fully clears at both ends.
    float sweep = mix(-0.3, 1.3, u_progress);
    float d = uv.x - sweep;

    float core = exp(-d * d / max(width * width * 0.02, 1e-5));
    float halo = exp(-d * d / max(width * width * 0.4, 1e-5))
               * exp(-pow(abs(uv.y - 0.5) * 2.0, 2.0) / 0.7);
    float glow = core + halo * 0.55;

    vec2 push = vec2(core * 0.03 * distort, 0.0);
    vec4 a = prism_texture(u_fromTexture, uv + push);
    vec4 b = prism_texture(u_toTexture, uv - push);

    float m = smoothstep(-softness, softness, -d);
    vec4 c = mix(a, b, clamp(m, 0.0, 1.0));
    c.rgb += flareColor * glow * intensity;

    gl_FragColor = c;
}
