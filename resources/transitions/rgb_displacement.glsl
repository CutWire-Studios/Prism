// RGB Displacement (drift-addons transitions-core/rgb_displacement)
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

const float tear = 0.12;
const float split = 18.0;
const float lines = 28.0;
const float steps = 24.0;

void main() {
    vec2 uv = v_texCoord;
    float peak = sin(u_progress * 3.14159265);

    // Quantising progress makes the tears hold for a few frames instead of crawling.
    float tick = floor(u_progress * steps);
    float band = floor(uv.y * lines);
    float h = hash21(vec2(band, tick));

    float shift = (h - 0.5) * 2.0 * tear * peak * step(0.45, h);
    vec2 uvT = vec2(uv.x + shift, uv.y);

    float s = split * peak / max(u_resolution.x, 1.0);
    vec4 a = vec4(prism_texture(u_fromTexture, uvT + vec2(s, 0.0)).r,
                  prism_texture(u_fromTexture, uvT).g,
                  prism_texture(u_fromTexture, uvT - vec2(s, 0.0)).b,
                  prism_texture(u_fromTexture, uvT).a);
    vec4 b = vec4(prism_texture(u_toTexture, uvT + vec2(s, 0.0)).r,
                  prism_texture(u_toTexture, uvT).g,
                  prism_texture(u_toTexture, uvT - vec2(s, 0.0)).b,
                  prism_texture(u_toTexture, uvT).a);

    gl_FragColor = mix(a, b, smoothstep(0.35, 0.65, u_progress));
}
