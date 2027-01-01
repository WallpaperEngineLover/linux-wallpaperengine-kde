#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor {
struct Tensor {
    std::vector<int64_t> shape;
    std::vector<float> values;
};

// A model of Wallpaper Engine's assets (assets/datasets/*.onnx) run with the system's ONNX Runtime. The library is
// looked up while running and is no build dependency: without it available () is false
class OnnxModel {
public:
    explicit OnnxModel (const std::filesystem::path& file);
    ~OnnxModel ();

    OnnxModel (const OnnxModel&) = delete;
    OnnxModel& operator= (const OnnxModel&) = delete;

    static bool available ();

    [[nodiscard]] Tensor
    run (const std::vector<std::pair<std::string, Tensor>>& inputs, const std::string& output) const;
    [[nodiscard]] std::vector<Tensor>
    run (const std::vector<std::pair<std::string, Tensor>>& inputs, const std::vector<std::string>& outputs) const;

private:
    struct Session;
    std::unique_ptr<Session> m_session;
};
}
