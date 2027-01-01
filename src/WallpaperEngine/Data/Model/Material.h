#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Types.h"

namespace WallpaperEngine::Data::Model {

enum BlendingMode {
    BlendingMode_Unknown = 0,
    BlendingMode_Normal = 1,
    BlendingMode_Translucent = 2,
    BlendingMode_Additive = 3,
    /** with MSAA its alpha picks the samples that are written; shadow casters test their albedo's alpha */
    BlendingMode_AlphaToCoverage = 4,
    // added in WE 2.9
    BlendingMode_Screen = 5,
    BlendingMode_Multiply = 6,
    BlendingMode_Subtractive = 7,
    BlendingMode_Exclusion = 8,
    BlendingMode_Lighten = 9,
    BlendingMode_Darken = 10,
    BlendingMode_Modulate2x = 11,
    BlendingMode_NegativeTint = 12,
    BlendingMode_InverseMultiply = 13,
    BlendingMode_ModulatedAdditive = 14,
    /** WE's internal state 14, no material names it: translucent colour, alpha ONE / INV_SRC_ALPHA (alpha over) */
    BlendingMode_AlphaOver = 15,
};

/** WE's blending index (0 normal, 1 translucent, 2 additive, 3 alphatocoverage, 4..13 the 2.9 modes) */
inline int weBlendingIndex (BlendingMode mode) {
    return mode == BlendingMode_Unknown ? 0 : static_cast<int> (mode) - 1;
}

/** everything but normal and alphatocoverage: drawn with the sorted transparent objects, never writes depth */
inline bool isBlended (BlendingMode mode) {
    return mode != BlendingMode_Unknown && mode != BlendingMode_Normal && mode != BlendingMode_AlphaToCoverage;
}

/** WE 2.9's NATIVEBLENDPREP, how a shader prepares its colour for the blend factors: 1 additive (fog fades to black), 2
 * alphatocoverage (a sharpened edge), 3 colour times alpha, 4 the same around the 0.5 of modulate2x; 0 not defined */
inline int nativeBlendPrep (BlendingMode mode) {
    switch (mode) {
	case BlendingMode_Additive:
	    return 1;
	case BlendingMode_AlphaToCoverage:
	    return 2;
	case BlendingMode_Screen:
	case BlendingMode_Multiply:
	case BlendingMode_Exclusion:
	case BlendingMode_NegativeTint:
	case BlendingMode_InverseMultiply:
	case BlendingMode_ModulatedAdditive:
	    return 3;
	case BlendingMode_Modulate2x:
	    return 4;
	default:
	    return 0;
    }
}

inline BlendingMode blendingFromWeIndex (int index) {
    return index < 0 || index > 13 ? BlendingMode_Normal : static_cast<BlendingMode> (index + 1);
}

enum CullingMode { CullingMode_Unknown = 0, CullingMode_Normal = 1, CullingMode_Disable = 2 };

enum DepthtestMode {
    DepthtestMode_Unknown = 0,
    DepthtestMode_Disabled = 1,
    DepthtestMode_Enabled = 2,
};

enum DepthwriteMode {
    DepthwriteMode_Unknown = 0,
    DepthwriteMode_Disabled = 1,
    DepthwriteMode_Enabled = 2,
};

struct MaterialPass {
    BlendingMode blending = BlendingMode_Unknown;
    CullingMode cullmode = CullingMode_Unknown;
    DepthtestMode depthtest = DepthtestMode_Unknown;
    DepthwriteMode depthwrite = DepthwriteMode_Unknown;
    std::string shader;
    TextureMap textures;
    TextureMap usertextures;
    ComboMap combos;
    ShaderConstantMap constants;
    std::string alphawriting = "default";
    /** WE 2.9 "colorwrite" (material +329): "disabled" draws depth only */
    bool colorWrite = true;
    /** WE material +334 bit 1: the pass's mesh goes into the shadow maps */
    bool castShadow = true;
    /** +334 bit 2 (WE 2.9): a blended pass casts too, alpha tested like alphatocoverage */
    bool castShadowAlphaToCoverage = false;
};

struct Material {
    std::string filename;
    std::vector<MaterialPassUniquePtr> passes;
};

}