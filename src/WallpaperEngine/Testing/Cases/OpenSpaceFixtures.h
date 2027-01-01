#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace OpenSpaceFixtures {
// tools/wecompare/probes/osmodel.py's billboard case (a plain quad and a billboard quad) with two named materials
inline const char* const TREE_OSMODEL = "{\"schema\":\"openspace.model.v1\",\"buffers\":[{\"uri\":\"tree.bin\","
					"\"byteLength\":456}],\"materials\":[{\"name\":\"Wall\",\"al"
					"bedoTexture\":\"wall.png\"},{\"name\":\"Leaf\",\"featureMaterial\":\"leafy\","
					"\"albedoTexture\":\"textures/leaf.png\"}],\"nodes"
					"\":[{\"name\":\"root\",\"translation\":[0,0,0],\"rotation\":[0,0,0,1],"
					"\"scale\":[1,1,1],\"parent\":-1},{\"name\":\"side\",\"tran"
					"slation\":[0,0,0],\"rotation\":[0,0,0,1],\"scale\":[1,1,1],\"parent\":0}],"
					"\"meshes\":[{\"name\":\"plain\",\"vertexBuffer\":{\""
					"buffer\":0,\"byteOffset\":0,\"byteLength\":128,\"vertexCount\":4,\"stride\":"
					"32,\"attributes\":{\"position\":{\"format\":\"floa"
					"t32x3\",\"byteOffset\":0},\"normal\":{\"format\":\"float32x3\",\"byteOffset\":"
					"12},\"uv0\":{\"format\":\"float32x2\",\"byteOffset"
					"\":24}}},\"indexBuffer\":{\"buffer\":0,\"byteOffset\":128,\"byteLength\":12,"
					"\"indexCount\":6,\"format\":\"uint16\"},\"submeshe"
					"s\":[{\"material\":0,\"firstIndex\":0,\"indexCount\":6}]},{\"name\":\"board\","
					"\"vertexBuffer\":{\"buffer\":0,\"byteOffset\":140"
					",\"byteLength\":128,\"vertexCount\":4,\"stride\":32,\"attributes\":{"
					"\"position\":{\"format\":\"float32x3\",\"byteOffset\":0},\""
					"normal\":{\"format\":\"float32x3\",\"byteOffset\":12},\"uv0\":{\"format\":"
					"\"float32x2\",\"byteOffset\":24}}},\"indexBuffer\":{\""
					"buffer\":0,\"byteOffset\":268,\"byteLength\":12,\"indexCount\":6,\"format\":"
					"\"uint16\"},\"submeshes\":[{\"material\":1,\"first"
					"Index\":0,\"indexCount\":6,\"billboard\":{\"mode\":\"view_rotation\","
					"\"localToMesh\":[[1,0,0,0],[0,1,0,0],[0,0,1,0],[0,0,"
					"0,1]],\"matrixLayout\":\"row_major\",\"coordinateSpace\":\"exported_mesh_"
					"local\",\"facingMode\":\"view_direction\",\"alignm"
					"entMode\":\"free\",\"upSpace\":\"camera\",\"sizeMode\":\"world\","
					"\"inheritScale\":true,\"rotationOffset\":[0,0,0,1],\"lighting"
					"NormalFactor\":0.0,\"bounds\":{\"center\":[0,0,0],\"radius\":40}}}]}],"
					"\"meshSets\":[{\"node\":0,\"meshes\":[0],\"defaultChoi"
					"ce\":0},{\"node\":1,\"meshes\":[1],\"defaultChoice\":0}],\"animations\":[{"
					"\"name\":\"idle\",\"id\":1,\"framesPerSecond\":1,\"fra"
					"meCount\":2,\"loop\":true,\"bounds\":{\"min\":[-200,-200,-200],\"max\":[200,"
					"200,200]},\"nodeTransforms\":{\"encoding\":\"fra"
					"me_major_float32_trs\",\"nodeCount\":2,\"buffer\":0,\"byteOffset\":280,"
					"\"byteLength\":160},\"parentSelections\":{\"encodin"
					"g\":\"frame_major_int16_parent_node_index\",\"nodeCount\":2,\"buffer\":0,"
					"\"byteOffset\":440,\"byteLength\":8},\"meshSelect"
					"ions\":{\"encoding\":\"frame_major_int16_mesh_set_choice\",\"nodeCount\":2,"
					"\"buffer\":0,\"byteOffset\":448,\"byteLength\":8"
					"}}]}";

inline const char* const TREE_BUFFER
    = "0000a0c20000c8c10000000000000000000000000000803f000000000000803f0000f0c10000c8c1000000000000000000000000000080"
      "3f0000803f0000803f0000a0c20000c8410000000000000000000000000000803f00000000000000000000f0c10000c841000000000000"
      "0000000000000000803f0000803f000000000000010002000100030002000000f0410000c8c10000000000000000000000000000803f00"
      "0000000000803f0000a0420000c8c10000000000000000000000000000803f0000803f0000803f0000f0410000c8410000000000000000"
      "000000000000803f00000000000000000000a0420000c8410000000000000000000000000000803f0000803f0000000000000100020001"
      "00030002000000000000000000000000000000000000000000000000000000803f0000803f0000803f0000803f00000000000000000000"
      "00000000000000000000000000000000803f0000803f0000803f0000803f00000000000000000000000000000000000000000000000000"
      "00803f0000803f0000803f0000803f0000000000000000000000000000000000000000000000000000803f0000803f0000803f0000803f"
      "ffff0000ffff00000000000000000000";

inline std::vector<uint8_t> bytesOfHex (const std::string& hex) {
    std::vector<uint8_t> out;

    for (size_t i = 0; i + 1 < hex.size (); i += 2) {
	out.push_back (static_cast<uint8_t> (std::stoi (hex.substr (i, 2), nullptr, 16)));
    }

    return out;
}
}
