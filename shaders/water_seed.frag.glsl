#version 460
layout(binding=1) uniform sampler2D depth;
layout(location=1) out float edge;
void main(){
    ivec2 p=ivec2(gl_FragCoord.xy)*2;
    float d=texelFetch(depth,p+ivec2(1,1),0).r;
    float jump=max(abs(d-texelFetch(depth,p,0).r),
                   max(abs(d-texelFetch(depth,p+ivec2(1,0),0).r),abs(d-texelFetch(depth,p+ivec2(0,1),0).r)));
    edge=float(jump>max(1.e-6,(1.-d)*.035));
    gl_FragDepth=d;
}
