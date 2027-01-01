#include "ShadowMapping.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/GlStateScope.h"
#include "WallpaperEngine/Render/RenderTarget.h"

#include <algorithm>
#include <cmath>

#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

using namespace WallpaperEngine::Render;

namespace {
// assets/shaders/shadowcaster.vert/.frag: WE gives the caster the mesh pass's
// SKINNING/MORPHING/MORPHING_NORMALS/BONECOUNT and binds "morph" to g_Texture1; one program switches
// them with u_Skinning/u_Morphing/u_MorphingNormals (g_Bones for BONECOUNT 128), ALPHATOCOVERAGE discards below 0.5
const char* kCasterVertex = R"(#version 330
uniform mat4 u_ModelViewProjection;
uniform mat4 u_Model;
uniform mat4 u_ViewProjection;
uniform mat3 u_NormalModel;
uniform bool u_Foliage;
uniform int u_LeavesUVMode;
uniform float u_Time;
uniform vec4 u_FoliageSpeeds;
uniform vec4 u_FoliageShape;
uniform vec4 u_FoliageMisc;
uniform bool u_Skinning;
uniform bool u_Morphing;
uniform bool u_MorphingNormals;
uniform bool u_NormalOutput;
uniform bool u_SpriteQuad;
uniform bool u_Billboard;
uniform mat4 u_BillboardBind;
uniform vec4 u_BillboardVars0;
uniform vec4 u_BillboardVars1;
uniform mat4x3 g_Bones[128];
uniform sampler2D g_Texture1;
uniform vec4 g_Texture1Resolution;
uniform uint g_MorphTargetCount;
uniform float g_MorphPositionScale;
uniform uint g_MorphOffsets[16];
uniform float g_MorphWeights[16];
in vec3 a_Position;
in vec3 a_PositionC1;
in vec3 a_Normal;
in vec2 a_TexCoord;
in uvec4 a_BlendIndices;
in vec4 a_BlendWeights;
in float a_LweVertexAlpha;
out vec2 v_TexCoord;
out vec3 v_WorldNormal;
out float v_VertexAlpha;

vec3 morphDelta (uint morphMapOffset, vec2 resolutionInv) {
    vec2 offset = 0.5 * resolutionInv;

    if (u_MorphingNormals) {
	uint morphMapIndex = (morphMapOffset * 6u) / 4u;
	float morphMapFlip = float ((morphMapOffset * 6u) % 4u);
	uint morphPixel1x = morphMapIndex % uint (g_Texture1Resolution.x);
	uint morphPixel1y = morphMapIndex / uint (g_Texture1Resolution.y);
	uint morphPixel2x = (morphMapIndex + 1u) % uint (g_Texture1Resolution.x);
	uint morphPixel2y = (morphMapIndex + 1u) / uint (g_Texture1Resolution.y);
	vec4 morphCol1 = textureLod (g_Texture1, vec2 (morphPixel1x, morphPixel1y) * resolutionInv + offset, 0.0);
	vec4 morphCol2 = textureLod (g_Texture1, vec2 (morphPixel2x, morphPixel2y) * resolutionInv + offset, 0.0);
	vec3 posDeltaV1 = morphCol1.xyz;
	vec3 posDeltaV2 = vec3 (morphCol1.zw, morphCol2.x);
	return mix (posDeltaV1, posDeltaV2, step (1.0, morphMapFlip));
    }

    uint morphMapIndex = (morphMapOffset * 3u) / 4u;
    float morphMapFlip = float ((morphMapOffset * 3u) % 4u);
    uint morphPixel1x = morphMapIndex % uint (g_Texture1Resolution.x);
    uint morphPixel1y = morphMapIndex / uint (g_Texture1Resolution.y);
    uint morphPixel2x = (morphMapIndex + 1u) % uint (g_Texture1Resolution.x);
    uint morphPixel2y = (morphMapIndex + 1u) / uint (g_Texture1Resolution.y);
    vec4 morphCol1 = textureLod (g_Texture1, vec2 (morphPixel1x, morphPixel1y) * resolutionInv + offset, 0.0);
    vec4 morphCol2 = textureLod (g_Texture1, vec2 (morphPixel2x, morphPixel2y) * resolutionInv + offset, 0.0);
    vec3 posDeltaV1 = morphCol1.xyz;
    vec3 posDeltaV2 = vec3 (morphCol1.w, morphCol2.xy);
    vec3 posDeltaV3 = vec3 (morphCol1.zw, morphCol2.x);
    vec3 posDeltaV4 = morphCol1.yzw;
    return mix (posDeltaV1, mix (posDeltaV4, mix (posDeltaV3, posDeltaV2, step (2.5, morphMapFlip)),
				 step (1.5, morphMapFlip)), step (0.5, morphMapFlip));
}

// base/model_vertex_v1.h ApplyMorphPositionNormal: with MORPHING_NORMALS the normal delta follows the position's
vec3 morphNormalDelta (uint morphMapOffset, vec2 resolutionInv) {
    vec2 offset = 0.5 * resolutionInv;
    uint morphMapIndex = (morphMapOffset * 6u) / 4u;
    float morphMapFlip = float ((morphMapOffset * 6u) % 4u);
    uint morphPixel1x = morphMapIndex % uint (g_Texture1Resolution.x);
    uint morphPixel1y = morphMapIndex / uint (g_Texture1Resolution.y);
    uint morphPixel2x = (morphMapIndex + 1u) % uint (g_Texture1Resolution.x);
    uint morphPixel2y = (morphMapIndex + 1u) / uint (g_Texture1Resolution.y);
    vec4 morphCol1 = textureLod (g_Texture1, vec2 (morphPixel1x, morphPixel1y) * resolutionInv + offset, 0.0);
    vec4 morphCol2 = textureLod (g_Texture1, vec2 (morphPixel2x, morphPixel2y) * resolutionInv + offset, 0.0);
    return mix (vec3 (morphCol1.w, morphCol2.xy), morphCol2.yzw, step (1.0, morphMapFlip));
}

float leavesUVWeight (vec2 uvs, vec2 uvBounds) {
    if (u_LeavesUVMode == 1) {
	return clamp ((1.0 - uvs.y - uvBounds.x) * uvBounds.y, 0.0, 1.0);
    } else if (u_LeavesUVMode == 2) {
	return clamp ((uvs.y - uvBounds.x) * uvBounds.y, 0.0, 1.0);
    } else if (u_LeavesUVMode == 3) {
	return clamp ((uvs.x - uvBounds.x) * uvBounds.y, 0.0, 1.0);
    } else if (u_LeavesUVMode == 4) {
	return clamp ((1.0 - uvs.x - uvBounds.x) * uvBounds.y, 0.0, 1.0);
    }
    return 1.0;
}

// assets/shaders/common_foliage.h CalcFoliageAnimation, the sway shadowcasterfoliage4.vert adds to the world position
vec3 foliageAnimation (vec3 worldPos, vec3 localPos, vec2 uvs) {
    float speedLeaves = u_FoliageSpeeds.x;
    float speedBase = u_FoliageSpeeds.y;
    float strengthLeaves = u_FoliageSpeeds.z;
    float strengthBase = u_FoliageSpeeds.w;
    float phase = u_FoliageShape.x;
    float scale = u_FoliageShape.y;
    float cutoff = u_FoliageShape.z;
    float treeHeight = u_FoliageShape.w;
    float treeRadius = u_FoliageMisc.x;
    float direction = u_FoliageMisc.y;
    vec2 uvBounds = u_FoliageMisc.zw;
    vec3 forward = vec3 (cos (direction), 0.0, sin (direction));
    vec3 up = vec3 (0.0, 1.0, 0.0);

    vec4 fastSines = sin (phase + speedLeaves * u_Time * vec4 (1.71717171, -1.56161616, -1.9333, 1.041666666)
			  + worldPos.xzzy * scale * 3.333);
    vec4 slowSines = sin (phase + speedBase * u_Time * vec4 (0.53333, -0.019841, -0.13888889, 0.0024801587)
			  + worldPos.xyyx * scale);
    fastSines = smoothstep (vec4 (cutoff) + fastSines * 0.1, vec4 (1.0 - cutoff) - fastSines.zwyx * 0.1,
			    fastSines * 0.5 + 0.5) * 2.0 - 1.0;
    float cutoffBase = cutoff * 0.6666;
    slowSines = smoothstep (vec4 (cutoffBase) + slowSines * 0.1, vec4 (1.0 - cutoffBase) - slowSines.zwyx * 0.1,
			    slowSines * 0.5 + 0.5) * 2.0 - 1.0;

    float leafMask = strengthLeaves * smoothstep (-1.2, -0.3, sin (dot (worldPos, forward) + speedBase * u_Time));
    float leafDistance = dot (localPos.xz, localPos.xz);
    float baseMask = smoothstep (0.0, treeHeight, localPos.y);

    vec2 blendParamsA = vec2 (treeRadius * treeRadius, treeRadius);
    vec2 blendParamsB = vec2 (treeRadius, treeRadius * treeRadius);
    vec2 blendParams = mix (blendParamsA, blendParamsB, step (1.0, treeRadius));
    leafMask *= mix (smoothstep (blendParams.x, blendParams.y, leafDistance), baseMask, baseMask)
	* leavesUVWeight (uvs, uvBounds);
    baseMask *= strengthBase;

    vec4 strengthMask = vec4 (leafMask, leafMask, baseMask, baseMask);
    return dot (strengthMask, vec4 (fastSines.xy, slowSines.xy)) * forward
	+ dot (strengthMask, vec4 (fastSines.zw, slowSines.zw)) * up;
}

vec3 billboardNormalize (vec3 direction) {
    return direction / sqrt (max (dot (direction, direction), 0.000000000001));
}

// common_billboard.h CalculateBillboardShadowDirection: the light's direction from the viewport's view projection
vec3 billboardShadowDirection (vec3 worldPivot) {
    vec4 columnX = u_ViewProjection * vec4 (1.0, 0.0, 0.0, 0.0);
    vec4 columnY = u_ViewProjection * vec4 (0.0, 1.0, 0.0, 0.0);
    vec4 columnZ = u_ViewProjection * vec4 (0.0, 0.0, 1.0, 0.0);
    vec3 rowX = vec3 (columnX.x, columnY.x, columnZ.x);
    vec3 rowY = vec3 (columnX.y, columnY.y, columnZ.y);
    vec3 rowW = vec3 (columnX.w, columnY.w, columnZ.w);
    vec3 direction;

    if (dot (rowW, rowW) > 0.0) {
	vec4 clip = u_ViewProjection * vec4 (worldPivot, 1.0);
	vec3 cofactorX = cross (rowY, rowW);
	vec3 cofactorY = cross (rowW, rowX);
	vec3 cofactorW = cross (rowX, rowY);

	direction = cofactorX * clip.x + cofactorY * clip.y + cofactorW * clip.w;

	if (dot (rowX, cofactorX) < 0.0) {
	    direction = -direction;
	}
    } else {
	// WE's depth row points away from the light (D3D), GL's ortho depth row towards it
	direction = -vec3 (columnX.z, columnY.z, columnZ.z);
    }

    float lengthSquared = dot (direction, direction);
    return lengthSquared > 0.0 ? direction / sqrt (lengthSquared) : vec3 (0.0, 0.0, -1.0);
}

// common_billboard.h ApplyBillboardPosition with BILLBOARD_SHADOW_PASS: a WE 2.9 billboard mesh turned to the light
// (or about its up axis when axial), from its bind frame, its bone and the model
vec3 billboardPosition (vec3 localOffset) {
    vec3 worldPivot = (u_BillboardBind * vec4 (0.0, 0.0, 0.0, 1.0)).xyz;
    vec3 worldAxisX = (u_BillboardBind * vec4 (1.0, 0.0, 0.0, 0.0)).xyz;
    vec3 worldAxisY = (u_BillboardBind * vec4 (0.0, 1.0, 0.0, 0.0)).xyz;
    vec3 worldAxisZ = (u_BillboardBind * vec4 (0.0, 0.0, 1.0, 0.0)).xyz;
    vec3 up = u_BillboardVars1.xyz;

    if (u_Skinning) {
	mat4x3 bone = g_Bones[a_BlendIndices.x];
	worldPivot = bone * vec4 (worldPivot, 1.0);
	worldAxisX = bone * vec4 (worldAxisX, 0.0);
	worldAxisY = bone * vec4 (worldAxisY, 0.0);
	worldAxisZ = bone * vec4 (worldAxisZ, 0.0);
	up = bone * vec4 (up, 0.0);
    }

    worldPivot = (u_Model * vec4 (worldPivot, 1.0)).xyz;
    worldAxisX = (u_Model * vec4 (worldAxisX, 0.0)).xyz;
    worldAxisY = (u_Model * vec4 (worldAxisY, 0.0)).xyz;
    worldAxisZ = (u_Model * vec4 (worldAxisZ, 0.0)).xyz;
    vec3 scale = vec3 (length (worldAxisX), length (worldAxisY), length (worldAxisZ));
    float handedness = dot (cross (worldAxisX, worldAxisY), worldAxisZ) < 0.0 ? -1.0 : 1.0;
    vec3 forward = billboardShadowDirection (worldPivot);
    vec3 right;

    if (u_BillboardVars0.y > 0.5) {
	up = (u_Model * vec4 (up, 0.0)).xyz;

	if (dot (up, up) < 0.000000000001) {
	    up = vec3 (0.0, 1.0, 0.0);
	}

	up = billboardNormalize (up);
	float viewDistanceSquared = dot (forward, forward);
	forward -= up * dot (forward, up);

	if (dot (forward, forward) < max (0.000000000001, viewDistanceSquared * 0.000000000001)) {
	    forward = abs (up.y) < 0.999 ? vec3 (0.0, 1.0, 0.0) : vec3 (0.0, 0.0, 1.0);
	    forward -= up * dot (forward, up);
	}

	forward = billboardNormalize (forward);
	right = billboardNormalize (cross (forward, up)) * handedness;
    } else {
	up = abs (forward.y) < 0.999 ? vec3 (0.0, 1.0, 0.0) : vec3 (0.0, 0.0, 1.0);
	right = billboardNormalize (cross (forward, up));
	up = billboardNormalize (cross (right, forward));
	right *= handedness;
    }

    vec3 offset = localOffset * scale;
    return worldPivot + right * offset.x + up * offset.y + forward * offset.z;
}

void main () {
    if (u_Billboard) {
	v_WorldNormal = vec3 (0.0, 0.0, 1.0);
	v_TexCoord = a_TexCoord;
	v_VertexAlpha = a_LweVertexAlpha;
	gl_Position = u_ViewProjection * vec4 (billboardPosition (a_PositionC1), 1.0);
	return;
    }

    // billboard4 with SPRITE places the quad from its UVs
    vec3 position = u_SpriteQuad ? vec3 (a_TexCoord.x - 0.5, 0.5 - a_TexCoord.y, 0.0) : a_Position;

    vec3 normal = a_Normal;

    if (u_Morphing) {
	vec2 resolutionInv = 1.0 / g_Texture1Resolution.xy;
	vec3 morphPos = vec3 (0.0);
	vec3 morphNormal = vec3 (0.0);

	for (uint morphTarget = 0u; morphTarget < min (g_MorphTargetCount, 16u); ++morphTarget) {
	    uint morphMapOffset = uint (gl_VertexID) + g_MorphOffsets[morphTarget];
	    morphPos += morphDelta (morphMapOffset, resolutionInv) * g_MorphWeights[morphTarget];

	    if (u_MorphingNormals && u_NormalOutput) {
		morphNormal += morphNormalDelta (morphMapOffset, resolutionInv) * g_MorphWeights[morphTarget];
	    }
	}

	position += morphPos * g_MorphPositionScale;

	if (u_MorphingNormals && u_NormalOutput) {
	    normal = normalize (normal + morphNormal * 3.465);
	}
    }

    vec3 localPosition = position;

    if (u_Skinning) {
	mat4x3 bone = g_Bones[a_BlendIndices.x] * a_BlendWeights.x + g_Bones[a_BlendIndices.y] * a_BlendWeights.y
	    + g_Bones[a_BlendIndices.z] * a_BlendWeights.z + g_Bones[a_BlendIndices.w] * a_BlendWeights.w;
	position = bone * vec4 (position, 1.0);
	normal = bone * vec4 (normal, 0.0);
    }

    v_WorldNormal = normalize (u_NormalModel * normal);

    v_TexCoord = a_TexCoord;
    v_VertexAlpha = a_LweVertexAlpha;

    if (u_Foliage) {
	vec3 worldPosition = (u_Model * vec4 (position, 1.0)).xyz;
	vec2 leafUVs = u_LeavesUVMode != 0 ? a_TexCoord : vec2 (1.0);
	worldPosition += foliageAnimation (worldPosition, localPosition, leafUVs);
	gl_Position = u_ViewProjection * vec4 (worldPosition, 1.0);
    } else {
	gl_Position = u_ModelViewProjection * vec4 (position, 1.0);
    }
}
)";

// the SSAO prepass at ultra also writes what WE's shader generator adds to a CAMERADEPTHNORMALS pixel shader: the
// interpolated v_WorldNormal as an octahedral RG8 normal, zero for a shader without one (a depth only occluder).
// u_AlphaTest 2 is shadowcasterpuppet.frag: texture alpha * g_Color4.a * vertex alpha below 0.5 is cut
const char* kCasterFragment = R"(#version 330
uniform sampler2D g_Texture0;
uniform int u_AlphaTest;
uniform float u_AlphaScale;
uniform bool u_NormalOutput;
uniform bool u_WriteNormal;
in vec2 v_TexCoord;
in vec3 v_WorldNormal;
in float v_VertexAlpha;
layout (location = 0) out vec4 o_Normal;

void main () {
    if (u_AlphaTest == 2) {
	if (texture (g_Texture0, v_TexCoord).a * u_AlphaScale * v_VertexAlpha < 0.5) {
	    discard;
	}
    } else if (u_AlphaTest != 0) {
	float alpha = texture (g_Texture0, v_TexCoord).a;
	alpha = (alpha - 0.5) / max (fwidth (alpha), 0.0001) + 0.5;

	if (alpha < 0.5) {
	    discard;
	}
    }

    o_Normal = vec4 (0.0);

    if (u_NormalOutput && u_WriteNormal) {
	vec3 normal = v_WorldNormal;
	float length = dot (abs (normal), vec3 (1.0));

	if (length > 0.00000001) {
	    normal /= length;
	    vec2 oct = normal.xy;

	    if (normal.z < 0.0) {
		oct = (1.0 - abs (oct.yx)) * (step (vec2 (0.0), oct) * 2.0 - 1.0);
	    }

	    o_Normal.rg = oct * (127.0 / 255.0) + (128.0 / 255.0);
	}
    }
}
)";

// WE's matrices put Direct3D's depth 0..1 into z and its viewport maps y = +1 to the first row of the target. The
// same memory layout in GL: y flipped and, unless the scene draws with a 0..1 clip z, z moved to -w..w; the window
// depth is then WE's depth value
glm::mat4 toGL (const glm::mat4& direct3D) {
    glm::mat4 convert (1.0f);
    convert[1][1] = -1.0f;

    if (!DepthRange::supported ()) {
	convert[2][2] = 2.0f;
	convert[3][2] = -1.0f;
    }

    return convert * direct3D;
}
}

ShadowMapping::ShadowMapping (Wallpapers::CScene& scene, std::shared_ptr<const CFBO> atlas) :
    m_scene (scene), m_atlas (std::move (atlas)) { }

ShadowMapping::~ShadowMapping () {
    if (this->m_program != GL_NONE) {
	glDeleteProgram (this->m_program);
    }
}

int ShadowMapping::tileSize (const int quality) {
    switch (quality) {
	case 3:
	    return 512;
	case 4:
	    return 1024;
	default:
	    return 256;
    }
}

glm::mat4 ShadowMapping::perspective (const float fovRadians, const float aspect, const float near, const float far) {
    // WE is XMMatrixPerspectiveFovRH with near and far swapped: 1 at the near plane, 0 at the far one
    const float height = 1.0f / std::tan (fovRadians * 0.5f);
    glm::mat4 projection (0.0f);

    projection[0][0] = height / aspect;
    projection[1][1] = height;
    projection[2][2] = near / (far - near);
    projection[2][3] = -1.0f;
    projection[3][2] = far * near / (far - near);

    return projection;
}

void ShadowMapping::setup () {
    this->m_program = Helpers::linkLogged (kCasterVertex, kCasterFragment, "Shadow caster shader");

    this->m_modelViewProjection = glGetUniformLocation (this->m_program, "u_ModelViewProjection");
    this->m_alphaTest = glGetUniformLocation (this->m_program, "u_AlphaTest");
    this->m_normals = glGetUniformLocation (this->m_program, "u_NormalOutput");
    this->m_puppetLocations = Objects::CImage::puppetCasterLocations (this->m_program);
    DrawStats::useProgram (this->m_program);
    glUniform1i (glGetUniformLocation (this->m_program, "g_Texture0"), 0);
    glUniform1i (glGetUniformLocation (this->m_program, "g_Texture1"), 1);
}

glm::ivec2 ShadowMapping::pack (std::vector<Entry>& entries) {
    // WE: rows of free space (x from, x to, y top, y bottom), the first one 8192 wide. A tile
    // goes into the first row with room for it, which then also leaves a column below it as a row of its own. Every
    // row it passes without room makes a new full width row below that one
    struct Row {
	uint16_t x0;
	uint16_t x1;
	uint16_t y0;
	uint16_t y1;
    };
    std::vector<Row> rows = { { 0, 0x2000, 0, 0 } };
    int width = 0;
    int height = 0;

    for (auto& entry : entries) {
	const int size = entry.size;

	for (size_t i = 0; i < rows.size (); i++) {
	    Row& row = rows[i];
	    row.y1 = static_cast<uint16_t> (std::max<int> (row.y1, row.y0 + size));

	    const auto rowHeight = static_cast<uint16_t> (row.y1 - row.y0);

	    if (static_cast<uint16_t> (row.x1 - row.x0) >= size && rowHeight >= size) {
		entry.x = row.x0;
		entry.y = row.y0;
		width = std::max (width, size + row.x0);
		height = std::max (height, row.y0 + size);
		row.x0 = static_cast<uint16_t> (row.x0 + size);

		if (rowHeight > 0) {
		    const Row below = { static_cast<uint16_t> (row.x0 - size), row.x0,
					static_cast<uint16_t> (row.y0 + size), row.y1 };
		    rows.push_back (below);
		}
		break;
	    }

	    const uint16_t top = row.y1;
	    rows.push_back ({ 0, 0x2000, top, top });
	}
    }

    return { width, height };
}

void ShadowMapping::render (std::vector<Entry>& entries) {
    if (entries.empty ()) {
	return;
    }

    if (this->m_program == GL_NONE) {
	this->setup ();
    }

    // the atlas grows to at least 2x2 and is only reallocated when it's too small on either side, then to exactly
    // the size the tiles need
    const glm::ivec2 needed = glm::max (pack (entries), glm::ivec2 (2));
    auto atlas = std::const_pointer_cast<CFBO> (this->m_atlas);

    if (static_cast<int> (atlas->getRealWidth ()) < needed.x || static_cast<int> (atlas->getRealHeight ()) < needed.y) {
	atlas->resize (needed.x, needed.y);
    }

    const auto atlasWidth = static_cast<float> (atlas->getRealWidth ());
    const auto atlasHeight = static_cast<float> (atlas->getRealHeight ());

    const GlTargetScope target;

    // clear to reversed far depth, draw GREATER with WE's shadow raster state: slope bias -4,
    // no culling (RenderDoc of live WE: NoCull, slope -4, D32)
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, atlas->getFramebuffer ());
    glDepthMask (GL_TRUE);
    clearDepth (0.0f);
    glColorMask (GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable (GL_BLEND);
    glEnable (GL_DEPTH_TEST);
    glDepthFunc (GL_GREATER);
    glDisable (GL_CULL_FACE);
    glEnable (GL_POLYGON_OFFSET_FILL);
    glPolygonOffset (-4.0f, 0.0f);
    DrawStats::useProgram (this->m_program);

    const Casters casters = this->collectCasters ();

    for (auto& entry : entries) {
	*entry.transform = glm::vec4 (
	    static_cast<float> (entry.x) / atlasWidth, static_cast<float> (entry.y) / atlasHeight,
	    static_cast<float> (entry.size) / atlasWidth, static_cast<float> (entry.size) / atlasHeight
	);

	if (entry.point) {
	    // six faces two across, three down, each half and a third of the tile (integer sizes like WE). The cube
	    // faces' projection gets [3][2] - 0.00333, pulling the depth away from the light
	    const int faceWidth = entry.size >> 1;
	    const int faceHeight = entry.size / 3;

	    for (int face = 0; face < 6; face++) {
		glm::mat4 biased = entry.viewProjection[face];
		biased[3][2] -= 0.00333f;

		glViewport (
		    entry.x + (face & 1) * faceWidth, entry.y + (face >> 1) * faceHeight, faceWidth, faceHeight
		);
		this->drawCasters (casters, toGL (biased), biased);
	    }
	    continue;
	}

	// every other shadow gets its depth pulled 0.0005 away from the light in clip space (the
	// viewport matrix's [3][2] - 0.0005), the lit materials compare against the matrix without it
	glm::mat4 biased = entry.viewProjection[0];
	biased[3][2] -= 0.0005f;

	glViewport (entry.x, entry.y, entry.size, entry.size);
	this->drawCasters (casters, toGL (biased), biased);
    }

    glDisable (GL_POLYGON_OFFSET_FILL);
    glPolygonOffset (0.0f, 0.0f);
    glDepthFunc (GL_LESS);
    glDisable (GL_DEPTH_TEST);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

ShadowMapping::Casters ShadowMapping::collectCasters () const {
    Casters casters;

    for (auto* object : this->m_scene.getObjectsByRenderOrder ()) {
	// WE mode 2: the scene's render list, objects with flags 0xC00 (models with a normal or
	// alphatocoverage material), visible and not drawn by a passthrough layer; sprite layers are WE 2.9's facing
	// quads, not drawn with the caster program
	if (object->is<Objects::CMesh> ()) {
	    auto* mesh = object->as<Objects::CMesh> ();

	    if (!mesh->isSprite () && this->m_scene.isShadowCasterVisible (*object)) {
		mesh->updateMatrices ();
		casters.meshes.push_back (mesh);
	    }
	} else if (
	    object->is<Objects::CImage> () && object->as<Objects::CImage> ()->castsPuppetShadow ()
	    && this->m_scene.isShadowCasterVisible (*object)
	) {
	    // WE 2.9: puppet image layers with castshadow (object flags 0x1800) through shadowcasterpuppet
	    casters.puppets.push_back (object->as<Objects::CImage> ());
	}
    }

    return casters;
}

void ShadowMapping::drawCasters (
    const Casters& casters, const glm::mat4& viewProjection, const glm::mat4& direct3D
) const {
    for (auto* mesh : casters.meshes) {
	mesh->renderShadowCaster (
	    this->m_program, this->m_modelViewProjection, this->m_alphaTest, viewProjection, direct3D
	);
    }

    for (auto* puppet : casters.puppets) {
	puppet->renderPuppetShadowCaster (this->m_puppetLocations, viewProjection, direct3D);
    }
}

void ShadowMapping::renderSceneDepth (
    const glm::mat4& viewProjection, const glm::mat4& cullViewProjection, const bool normals
) {
    if (this->m_program == GL_NONE) {
	this->setup ();
    }

    DrawStats::useProgram (this->m_program);
    glUniform1i (this->m_normals, normals ? 1 : 0);

    // WE's prepass list: models and sprites in their solid phase (object flag 0x200), image layers never get that
    // flag, particles are listed but leave the AO unchanged (live probe)
    for (auto* object : this->m_scene.getObjectsByRenderOrder ()) {
	if (!this->m_scene.isSsaoOccluder (*object)) {
	    continue;
	}

	auto* mesh = object->as<Objects::CMesh> ();

	mesh->updateMatrices ();
	mesh->renderShadowCaster (
	    this->m_program, this->m_modelViewProjection, this->m_alphaTest, viewProjection, cullViewProjection, true
	);
    }

    glUniform1i (this->m_normals, 0);
}
