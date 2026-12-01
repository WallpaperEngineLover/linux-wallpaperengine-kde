#version 330
uniform float g_Progress;
uniform float g_Hash;
uniform float g_AspectRatio;
uniform mat4 u_ViewProjection;

out vec2 v_TexCoord;
#if FADEEFFECT == 23
out vec2 v_TexCoordBase;
out vec3 v_WorldPos;
out vec3 v_WorldNormal;

layout (location = 0) in vec3 a_Position;
layout (location = 1) in vec2 a_TexCoord;
layout (location = 2) in vec3 a_Center;
layout (location = 3) in vec3 a_Normal;
#endif

float hsm (float e0, float e1, float x) { float t = clamp ((x - e0) / (e1 - e0), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
float saturate (float x) { return clamp (x, 0.0, 1.0); }

float nrand (vec2 uv) {
    return fract (sin (dot (uv, vec2 (12.9898, 78.233))) * 43758.5453);
}

vec2 rotateFloat2 (vec2 v, float r) {
    vec2 cs = vec2 (cos (r), sin (r));
    return vec2 (v.x * cs.x - v.y * cs.y, v.x * cs.y + v.y * cs.x);
}

#if FADEEFFECT == 23
// the numbers are the rows of Direct3D's matrix, so a GLSL matrix times a vector is HLSL's mul (vector, matrix)
mat4 rotation3d (vec3 axis, float angle) {
    axis = normalize (axis);
    float s = sin (angle);
    float c = cos (angle);
    float oc = 1.0 - c;

    return mat4 (
	oc * axis.x * axis.x + c,           oc * axis.x * axis.y - axis.z * s,  oc * axis.z * axis.x + axis.y * s,  0.0,
	oc * axis.x * axis.y + axis.z * s,  oc * axis.y * axis.y + c,           oc * axis.y * axis.z - axis.x * s,  0.0,
	oc * axis.z * axis.x - axis.y * s,  oc * axis.y * axis.z + axis.x * s,  oc * axis.z * axis.z + c,           0.0,
	0.0,                                0.0,                                0.0,                                1.0
    );
}

void main () {
    v_TexCoord = a_TexCoord;

    // Glass shatter
    vec3 axis = vec3 (nrand ((a_Center * 247.0).xy), nrand ((a_Center * 115.0).xy), nrand ((a_Center * 531.0).xy));
    axis -= vec3 (0.5);
    axis = normalize (axis);

    float centerDistance = saturate (length (a_Center));
    float animProgress = centerDistance * 0.05;
    animProgress = pow (hsm (0.4, 0.8, g_Progress - animProgress), 0.5);

    vec3 center = a_Center;
    vec3 position = a_Position - center;

    // Move them out of the center
    center = center * (1.0 + saturate ((g_Progress - 0.4) * (1.0 / 0.6)) * 4.0);

    // Move pieaces up and down linearly
    center.y += pow (saturate ((g_Progress - 0.4) * 2.5), 0.5) * 2.0 + saturate ((g_Progress - 0.4)) * -5.0;

    // Apply creak offset
    float creakTimer = hsm (0.0, 0.06, g_Progress) * 0.05 + hsm (0.1, 0.14, g_Progress) * 0.08
	+ hsm (0.3, 0.36, g_Progress) * 0.15;
    float creakAmt = max (abs (a_TexCoord.x - 0.5), abs (a_TexCoord.y - 0.5)) * 0.5;
    float creakSmooth = 0.1;
    creakAmt = hsm (creakAmt, creakAmt + creakSmooth, creakTimer);

    float creakRand = nrand (position.xy * 100.0);
    vec2 creakOffset = vec2 (0.02 / g_AspectRatio, 0.02) * (0.5 + creakRand * 1.0);
    position.xy *= mix (vec2 (1.0), max (vec2 (step (a_Position.z, -0.0001)), 1.0 - creakOffset), creakAmt);

    mat4 anim = rotation3d (axis, animProgress * g_Progress * 10.0);
    mat4 animLight = rotation3d (axis, animProgress * g_Progress * 10.0 + creakAmt * 0.25);
    position = (anim * vec4 (position, 0.0)).xyz;

    position += center;

    vec3 worldSpaceNormal = (animLight * vec4 (a_Normal, 0.0)).xyz;
    vec4 screenSpaceNormal = u_ViewProjection * vec4 (worldSpaceNormal, 0.0);

    screenSpaceNormal.xyz = normalize (screenSpaceNormal.xyz);

    v_TexCoordBase = v_TexCoord;
    v_TexCoord.x -= screenSpaceNormal.x * 0.1;
    v_TexCoord.y -= screenSpaceNormal.y * 0.1;

    v_TexCoordBase = mix (v_TexCoord, v_TexCoordBase, 0.1);

    gl_Position = u_ViewProjection * vec4 (position, 1.0);
    v_WorldPos = position;
    v_WorldNormal = worldSpaceNormal;
}
#elif FADEEFFECT == 16
// Bricks: the original builds them in a geometry shader, one point in, 4 sets of 7 bricks out
const float BRICK_WIDTH = 2.0 * 0.333334;
const float BRICK_HEIGHT = 0.25;

vec2 uvsFromInitialPosition (vec2 initialPosition) {
    vec2 uvs = initialPosition * 0.5 + vec2 (0.5, 0.5);
    uvs.y = 1.0 - uvs.y;
    return uvs;
}

void main () {
    int set = gl_InstanceID / 7;
    int slot = gl_InstanceID - set * 7;
    vec2 pos;

    if (slot < 3) {
	pos = vec2 (-1.0 + float (slot) * BRICK_WIDTH, -1.0 + float (set) * 2.0 * BRICK_HEIGHT);
    } else {
	pos = vec2 (-1.0 - BRICK_WIDTH * 0.5 + float (slot - 3) * BRICK_WIDTH, -1.0 + float (set) * 2.0 * BRICK_HEIGHT + BRICK_HEIGHT);
    }

    vec2 size = vec2 (BRICK_WIDTH, BRICK_HEIGHT);
    vec2 origin = pos + vec2 (BRICK_WIDTH * 0.5, BRICK_HEIGHT * 0.5);

    float animPosY = origin.y * 0.5 + 0.5;
    float animPosX = origin.x * 0.5 + 0.5;
    float fallDuration = 0.3;
    float fallOffset = hsm (0.0, fallDuration, g_Progress * (1.0 + fallDuration * 1.5) - animPosY - animPosX * 0.2);
    fallOffset = pow (fallOffset, 2.0);

    vec2 animOrigin = origin;
    animOrigin.y -= fallOffset * (animPosY + 0.2) * 2.6;
    animOrigin.x += fallOffset * origin.x * 0.333;

    float angle = fallOffset * 3.0 * -origin.x;

    vec2 halfSize = size * 0.5;
    halfSize *= vec2 (g_AspectRatio, 1.0);
    vec2 halfSizeAnimX = rotateFloat2 (vec2 (halfSize.x, 0.0), angle);
    vec2 halfSizeAnimY = rotateFloat2 (vec2 (0.0, halfSize.y), angle);
    halfSizeAnimX /= vec2 (g_AspectRatio, 1.0);
    halfSizeAnimY /= vec2 (g_AspectRatio, 1.0);

    // strip order of the original: (0,0), (0,1), (1,0), (1,1)
    float sx = float (gl_VertexID >> 1) * 2.0 - 1.0;
    float sy = float (gl_VertexID & 1) * 2.0 - 1.0;

    gl_Position = vec4 (animOrigin + halfSizeAnimX * sx + halfSizeAnimY * sy, 0.0, 1.0);
    v_TexCoord = uvsFromInitialPosition (origin + size * 0.5 * vec2 (sx, sy));
}
#else
void main () {
    // the geometry shader's quad: (-1,-1) (-1,1) (1,-1) (1,1) with uvs (0,1) (0,0) (1,1) (1,0)
    vec2 corner = vec2 (float (gl_VertexID >> 1), float (gl_VertexID & 1));
    gl_Position = vec4 (corner.x * 2.0 - 1.0, corner.y * 2.0 - 1.0, 0.0, 1.0);
    v_TexCoord = vec2 (corner.x, 1.0 - corner.y);
}
#endif
