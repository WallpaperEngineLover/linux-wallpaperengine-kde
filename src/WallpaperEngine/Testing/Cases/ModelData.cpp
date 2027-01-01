#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "WallpaperEngine/Render/ModelData.h"

using namespace WallpaperEngine::Render::ModelData;

namespace {
ShapeConfig positions (size_t floats, uint32_t format = FORMAT_POSITION) {
    ShapeConfig shape;
    shape.vertices.assign (floats, 0.0f);
    shape.hasVertices = true;
    shape.format = format;
    shape.material = "materials/util/flat.json";
    return shape;
}

const MaterialCheck anyMaterial = [] (const std::string&, uint32_t) { return Error::None; };
}

TEST_CASE ("WE 2.9 model data errors carry the 2.9 messages") {
    CHECK (std::string (errorMessage (Error::CannotAddShapes)) == "Cannot add shapes in IModelData.applyData");
    CHECK (
	std::string (errorMessage (Error::VertexFormatRequired))
	== "vertexFormat is required when IModelData.replaceData creates or rebuilds a buffer."
    );
    CHECK (std::string (errorMessage (Error::TooManyShapes)) == "Too many shapes for the model material buffer.");
}

TEST_CASE (
    "replaceData refuses a rebuild without a format or with a buffer the stride does not divide, before changing "
    "anything"
) {
    Store store;
    Error error = Error::None;
    Config config;
    config.shapes = { positions (9) };
    const uint32_t token = store.create (config, anyMaterial, error);

    REQUIRE (error == Error::None);
    REQUIRE (token != 0);

    // a static buffer is rebuilt by replaceData: without a format that is 14
    Config noFormat;
    noFormat.shapes = { positions (9, 0) };
    store.apply (token, noFormat, true, anyMaterial, error);
    CHECK (error == Error::VertexFormatRequired);

    // with a format whose 12 byte stride does not divide 40 bytes it is 3
    Config badSize;
    badSize.shapes = { positions (10) };
    store.apply (token, badSize, true, anyMaterial, error);
    CHECK (error == Error::InconsistentVertexBufferSize);

    // a new shape past the last one is checked as well, the first shape left alone
    Config added;
    added.shapes = { ShapeConfig {}, positions (9, 0) };
    added.shapes[0].hasVertices = false;
    store.apply (token, added, true, anyMaterial, error);
    CHECK (error == Error::VertexFormatRequired);

    const auto model = store.acquire (static_cast<int> (token));
    REQUIRE (model != nullptr);
    CHECK (model->meshes.size () == 1);
    CHECK (model->meshes[0].vertices.size () == 9 * sizeof (float));

    Config fine;
    fine.shapes = { positions (18) };
    store.apply (token, fine, true, anyMaterial, error);
    CHECK (error == Error::None);
    CHECK (model->meshes[0].vertices.size () == 18 * sizeof (float));
}

TEST_CASE ("replaceData takes a new shape behind one it adds and deletes at once") {
    Store store;
    Error error = Error::None;
    Config config;
    config.shapes = { positions (9) };
    const uint32_t token = store.create (config, anyMaterial, error);

    REQUIRE (token != 0);

    Config replaced;
    replaced.shapes = { positions (9), positions (9), positions (18) };
    replaced.shapes[1].deleteShape = true;
    store.apply (token, replaced, true, anyMaterial, error);
    CHECK (error == Error::None);

    const auto model = store.acquire (static_cast<int> (token));
    REQUIRE (model != nullptr);
    REQUIRE (model->meshes.size () == 2);
    CHECK (model->meshes[0].vertices.size () == 9 * sizeof (float));
    CHECK (model->meshes[1].vertices.size () == 18 * sizeof (float));
}
