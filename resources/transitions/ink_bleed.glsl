// Ink Bleed (drift-addons transitions-core/ink_bleed)
// Integer grid hash — the float fract() form of this can differ by an LSB
// across scrubs on Apple's GL, which made ink_bleed fail the determinism test.
// GLSL 1.20 has no uint or bitwise ops: the 32-bit value is held as four exact 8-bit limbs
// (x = least significant) in a vec4 and the original wrapping uint arithmetic is reproduced.
vec4 u32FromFloat(float x) {
    return vec4(mod(x, 256.0), mod(floor(x / 256.0), 256.0), mod(floor(x / 65536.0), 256.0), mod(floor(x / 16777216.0), 256.0));
}

vec4 u32Mul(vec4 a, vec4 k) {
    float c = a.x * k.x;
    float r0 = mod(c, 256.0);
    c = a.x * k.y + a.y * k.x + floor(c / 256.0);
    float r1 = mod(c, 256.0);
    c = a.x * k.z + a.y * k.y + a.z * k.x + floor(c / 256.0);
    float r2 = mod(c, 256.0);
    c = a.x * k.w + a.y * k.z + a.z * k.y + a.w * k.x + floor(c / 256.0);
    float r3 = mod(c, 256.0);
    return vec4(r0, r1, r2, r3);
}

vec4 u32Xor(vec4 a, vec4 b) {
    vec4 r = vec4(0.0);
    float bit = 1.0;
    for (int i = 0; i < 8; ++i) {
        r += bit * mod(floor(a / bit) + floor(b / bit), 2.0);
        bit *= 2.0;
    }
    return r;
}

float hash21(vec2 p) {
    vec2 ip = floor(p);
    vec4 n = u32Xor(u32Mul(u32FromFloat(ip.x), vec4(149.0, 100.0, 53.0, 95.0)),
                    u32Mul(u32FromFloat(ip.y), vec4(185.0, 190.0, 54.0, 227.0)));
    n = u32Xor(n, u32Mul(n, vec4(0.0, 32.0, 0.0, 0.0))); // n ^= n << 13u
    n = u32Mul(n, vec4(97.0, 159.0, 241.0, 75.0));
    return (n.x + n.y * 256.0 + n.z * 65536.0 + n.w * 16777216.0) * (1.0 / 4294967296.0);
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

float aspectRatio() { return u_resolution.x / max(u_resolution.y, 1.0); }

const float scale = 6.0;
const float distort = 0.55;
const float darkness = 0.7;
const float softness = 0.04;
const vec3 inkColor = vec3(0.039216, 0.027451, 0.062745);

void main() {
    vec2 uv = v_texCoord;
    float aspect = aspectRatio();
    vec2 p = vec2(uv.x * aspect, uv.y);

    // Three drops spreading into each other, their fronts chewed up by fbm.
    vec2 c1 = vec2(0.30 * aspect, 0.35);
    vec2 c2 = vec2(0.78 * aspect, 0.62);
    vec2 c3 = vec2(0.52 * aspect, 0.18);
    float d = min(min(distance(p, c1), distance(p, c2)), distance(p, c3));

    float n = fbm(uv * scale) - 0.5;
    float th = d * 1.5 + n * distort - u_progress * (1.7 + distort);

    float m = 1.0 - smoothstep(-softness, softness, th);
    vec4 c = mix(prism_texture(u_fromTexture, uv), prism_texture(u_toTexture, uv), m);

    // Dark rim where the paper is still soaking.
    float rim = smoothstep(softness * 3.0, 0.0, abs(th));
    float alive = 1.0 - smoothstep(0.9, 1.0, u_progress);
    c.rgb = mix(c.rgb, inkColor, rim * darkness * alive);

    gl_FragColor = c;
}
