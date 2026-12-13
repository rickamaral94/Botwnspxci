#version 450
layout(set=0,binding=0) uniform sampler2D t; layout(location=0) out vec4 o;
void main(){ vec4 c = texelFetch(t, ivec2(gl_FragCoord.xy), 0); o = vec4(c.r, 1, 0, 1); }
