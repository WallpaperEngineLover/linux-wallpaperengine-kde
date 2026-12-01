#!/usr/bin/env python3
"""Translates WE's playlist transition pixel shader (assets/shaders/HLSL/dx11playlisttransition.frag, Direct3D 11) to GLSL 330 and
writes src/WallpaperEngine/Render/WeTransitionShaders.cpp together with the vertex shader next to this script.

    tools/reversing/hlsl_transition_to_glsl.py <dx11playlisttransition.frag> <out .cpp>

The effect code is kept as it is, one `#if FADEEFFECT == n` branch per effect: only the types, the intrinsics (lerp, frac, saturate,
atan2, ddx/ddy), the texture reads (SampleLevel -> sampleOld/textureLod) and the names GLSL reserves (smooth, distance) change. The
vertex shader (full screen quad, bricks without the geometry shader, glass shatter) is we_transitions/transition.vert.glsl.
Every effect can be checked with `glslangValidator -l -S frag -DFADEEFFECT=<n>` on the extracted text.
"""
import os
import re
import sys

import re,sys
src=open(sys.argv[1]).read()

def split_args(s):
    out=[];d=0;cur=''
    for ch in s:
        if ch=='(' : d+=1
        if ch==')' : d-=1
        if ch==',' and d==0: out.append(cur.strip());cur=''
        else: cur+=ch
    out.append(cur.strip()); return out

def replace_calls(text,name,fn):
    key=name+'('
    i=0;res=''
    while True:
        j=text.find(key,i)
        if j<0: res+=text[i:]; break
        if j>0 and (text[j-1].isalnum() or text[j-1]=='_'):
            res+=text[i:j+len(key)]; i=j+len(key); continue
        res+=text[i:j]
        k=j+len(key);d=1
        while d>0:
            if text[k]=='(':d+=1
            elif text[k]==')':d-=1
            k+=1
        args=split_args(text[j+len(key):k-1])
        res+=fn(args); i=k
    return res

start=src.index('float2 rotateFloat2')
body=src[start:src.index('PS_OUTPUT main')]
body=re.sub(r'g_Texture0MipMapped\.SampleLevel\(','TEX0.SampleLevel(',body)
body=re.sub(r'g_Texture0\.SampleLevel\(','TEX0.SampleLevel(',body)
body=body.replace('TEX0.SampleLevel(','__S0(')
body=replace_calls(body,'__S0',lambda a:'sampleOld(%s, %s)'%(a[1],a[2]))
body=re.sub(r'g_Texture1Noise\.SampleLevel\(','__S1(',body)
body=re.sub(r'g_Texture2Clouds\.SampleLevel\(','__S2(',body)
body=replace_calls(body,'__S1',lambda a:'textureLod(u_Noise, %s, %s)'%(a[1],a[2]))
body=replace_calls(body,'__S2',lambda a:'textureLod(u_Clouds, %s, %s)'%(a[1],a[2]))
# HLSL widens a scalar where a vector is expected, GLSL does not (Mesa refuses these three, glslang does not)
for a, b in (
    ('lerp(color.rgb, (float)0.0,', 'lerp(color.rgb, vec3(0.0),'),
    ('float3 outsideColor = snoise(float3(texCoordOrig * float2(g_AspectRatio, 1.0) * 100.0, progress * 10.0));',
     'float3 outsideColor = float3(snoise(float3(texCoordOrig * float2(g_AspectRatio, 1.0) * 100.0, progress * 10.0)));'),
    ('pow(abs(texCoordOffset), 2.0)', 'pow(abs(texCoordOffset), (float2)2.0)'),
):
    assert a in body, a
    body = body.replace(a, b)
body=re.sub(r'\(float([234])\)\s*(\([^()]*(?:\([^()]*\)[^()]*)*\)|[A-Za-z_][\w.]*(?:\([^()]*\))?|-?[\d.]+)',lambda m:'vec%s(%s)'%(m.group(1),m.group(2)),body)
body=re.sub(r'\(float\)\s*','',body)
for a,b in (('float2','vec2'),('float3','vec3'),('float4','vec4'),('float4x4','mat4')):
    body=re.sub(r'\b%s\b'%a,b,body)
body=body.replace('vec4x4','mat4')
body=re.sub(r'\bfrac\(','fract(',body)
body=re.sub(r'\blerp\(','mix(',body)
body=re.sub(r'\batan2\(','atan2_(',body)
body=re.sub(r'\bsmooth\b','sm',body)
body=re.sub(r'\bdistance\b','dist_',body)
body=re.sub(r'const in int octaves','int octaves',body)
body=re.sub(r'\bin float2\b|\bin vec2\b','vec2',body)
body=re.sub(r'\bIN\.','',body)
body=body.replace('float4 PerformEffect(VS_OUTPUT IN, ','vec4 PerformEffect(')
body=body.replace('vec4 PerformEffect(VS_OUTPUT IN, ','vec4 PerformEffect(')
body=re.sub(r'smoothstep\(','hsm(',body)

frag_head='''#version 330
uniform float g_Progress;
uniform float g_Hash;
uniform float g_Hash2;
uniform float g_Random;
uniform float g_AspectRatio;
uniform float g_Width;
uniform float g_Height;
uniform sampler2D u_Old;
uniform sampler2D u_Noise;
uniform sampler2D u_Clouds;

in vec2 v_TexCoord;
#if FADEEFFECT == 23
in vec2 v_TexCoordBase;
in vec3 v_WorldPos;
in vec3 v_WorldNormal;
#endif
out vec4 outColor;

// HLSL's smoothstep also takes a first edge above the second one
float hsm (float e0, float e1, float x) { float t = clamp ((x - e0) / (e1 - e0), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
vec2 hsm (vec2 e0, vec2 e1, vec2 x) { vec2 t = clamp ((x - e0) / (e1 - e0), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
vec3 hsm (vec3 e0, vec3 e1, vec3 x) { vec3 t = clamp ((x - e0) / (e1 - e0), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
float saturate (float x) { return clamp (x, 0.0, 1.0); }
vec2 saturate (vec2 x) { return clamp (x, 0.0, 1.0); }
vec3 saturate (vec3 x) { return clamp (x, 0.0, 1.0); }
float atan2_ (float y, float x) { return atan (y, x); }
#define ddx(x) dFdx (x)
// the shader's uv runs top down like Direct3D's, the window's rows run bottom up
#define ddy(x) (-dFdy (x))

// the held frame is stored the way the window's rows run
vec4 sampleOld (vec2 uv, float lod) { return textureLod (u_Old, vec2 (uv.x, 1.0 - uv.y), lod); }

'''
frag_tail='''
void main () {
    outColor = PerformEffect (v_TexCoord, g_Progress);
}
'''

frag = frag_head + body + frag_tail
vert = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'we_transitions', 'transition.vert.glsl')).read()
assert ')GLSL' not in frag and ')GLSL' not in vert
cpp = (
    '// generated by tools/reversing/hlsl_transition_to_glsl.py from WE 2.8.42 dx11playlisttransition.frag, do not edit\n'
    '#include "WeTransitions.h"\n\nnamespace WallpaperEngine::Render::WeTransition {\n'
    'const char* vertexShaderSource () {\n    return R"GLSL(' + vert + ')GLSL";\n}\n\n'
    'const char* fragmentShaderSource () {\n    return R"GLSL(' + frag + ')GLSL";\n}\n}\n'
)
open(sys.argv[2], 'w').write(cpp)
