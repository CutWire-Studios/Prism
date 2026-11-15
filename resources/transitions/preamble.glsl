#version 120
varying vec2 v_texCoord;
uniform sampler2D u_fromTexture;
uniform sampler2D u_toTexture;
uniform vec2 u_resolution;
uniform float u_progress;
// Transition space has v == 0 at the top of the frame; set when the inputs store the top row at v == 1.
uniform float u_flipInput;

vec4 prism_texture(sampler2D s, vec2 uv) {
    return texture2D(s, vec2(uv.x, u_flipInput > 0.5 ? 1.0 - uv.y : uv.y));
}
