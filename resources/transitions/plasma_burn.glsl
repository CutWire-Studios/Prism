// Plasma Burn (drift-addons transitions-core/plasma_burn)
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

const float scale = 5.0;
const float intensity = 1.0;
const float edgeWidth = 0.07;
const vec3 hotColor = vec3(1.000000, 0.941176, 0.627451);
const vec3 coolColor = vec3(1.000000, 0.313725, 0.031373);

void main() {
    vec2 uv = v_texCoord;
    float n = fbm(uv * scale + vec2(u_progress * 0.4, u_progress * 0.25));

    // The burn front sweeps the whole noise range so p=0 is all A and p=1 is all B.
    float front = mix(-0.15, 1.15, u_progress);
    float d = n - front;

    float m = 1.0 - smoothstep(0.0, 0.04, d);
    vec4 c = mix(prism_texture(u_fromTexture, uv), prism_texture(u_toTexture, uv), m);

    // Emissive band riding just ahead of the front, extinguished as it runs out.
    float band = smoothstep(edgeWidth, 0.0, abs(d));
    float alive = 1.0 - smoothstep(0.88, 1.0, u_progress);
    vec3 fire = mix(coolColor, hotColor, smoothstep(edgeWidth, 0.0, abs(d + 0.02)));
    c.rgb += fire * band * intensity * alive;

    gl_FragColor = c;
}
