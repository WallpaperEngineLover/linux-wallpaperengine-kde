#include "OnnxModel.h"

#include <algorithm>
#include <cstdlib>
#include <dlfcn.h>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace WallpaperEngine::Editor {
namespace {
    // positions in the runtime's function table, which only ever grows at its end
    enum Call : size_t {
	GetErrorMessage = 2,
	CreateEnv = 3,
	CreateSession = 7,
	Run = 9,
	CreateSessionOptions = 10,
	SetOptimizationLevel = 23,
	SetThreads = 24,
	CreateTensor = 49,
	TensorData = 51,
	DimensionsCount = 61,
	Dimensions = 62,
	ShapeInfo = 65,
	CreateCpuMemory = 69,
	ReleaseEnv = 92,
	ReleaseStatus = 93,
	ReleaseMemory = 94,
	ReleaseSession = 95,
	ReleaseValue = 96,
	ReleaseShapeInfo = 99,
	ReleaseSessionOptions = 100,
    };

    constexpr uint32_t ApiVersion = 11;
    constexpr int LogErrors = 3;
    constexpr int OptimizeAll = 99;
    constexpr int FloatElements = 1;

    struct ApiBase {
	void* const* (*api) (uint32_t);
	const char* (*version) ();
    };

    // Debian and Fedora only have the full version in the name (libonnxruntime.so.1.21, .so.1.22.2), which no fixed
    // name
    // finds
    std::vector<std::string> librariesIn (const std::filesystem::path& folder) {
	constexpr std::string_view stem = "libonnxruntime.so";
	std::vector<std::pair<std::vector<int>, std::string>> found;
	std::error_code failure;

	for (const auto& entry : std::filesystem::directory_iterator (folder, failure)) {
	    const std::string name = entry.path ().filename ();

	    if (!name.starts_with (stem)) {
		continue;
	    }

	    std::vector<int> version;
	    std::istringstream numbers (name.substr (stem.size ()));

	    for (std::string part; std::getline (numbers, part, '.');) {
		version.push_back (std::atoi (part.c_str ()));
	    }

	    found.emplace_back (std::move (version), entry.path ());
	}

	std::ranges::sort (found, std::greater<> ());

	std::vector<std::string> paths;

	paths.reserve (found.size ());
	for (auto& [version, path] : found) {
	    paths.push_back (std::move (path));
	}

	return paths;
    }

    std::vector<std::string> candidates () {
	const char* chosen = std::getenv ("LWE_ONNXRUNTIME");
	std::vector<std::string> names;
	std::error_code failure;

	if (chosen != nullptr && std::filesystem::is_directory (chosen, failure)) {
	    return librariesIn (chosen);
	}

	if (chosen != nullptr && *chosen != '\0') {
	    return { chosen };
	}

	names = { "libonnxruntime.so.1", "libonnxruntime.so" };

	for (const char* folder :
	     { "/usr/local/lib", "/usr/local/lib64", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/lib" }) {
	    for (auto& path : librariesIn (folder)) {
		names.push_back (std::move (path));
	    }
	}

	return names;
    }

    void* const* table () {
	static void* const* const loaded = [] () -> void* const* {
	    for (const std::string& name : candidates ()) {
		void* library = dlopen (name.c_str (), RTLD_NOW | RTLD_LOCAL);

		if (library == nullptr) {
		    continue;
		}

		if (const auto base = reinterpret_cast<const ApiBase* (*)()> (dlsym (library, "OrtGetApiBase"))) {
		    if (void* const* api = base ()->api (ApiVersion)) {
			return api;
		    }
		}

		dlclose (library);
	    }

	    return nullptr;
	}();

	return loaded;
    }

    template <typename Result, typename... Arguments> Result plain (Call call, Arguments... arguments) {
	return reinterpret_cast<Result (*) (Arguments...)> (table ()[call]) (arguments...);
    }

    template <typename... Arguments> void checked (Call call, Arguments... arguments) {
	if (void* status = plain<void*> (call, arguments...)) {
	    const std::string message = plain<const char*> (GetErrorMessage, static_cast<const void*> (status));

	    plain<void> (ReleaseStatus, status);

	    throw std::runtime_error ("onnxruntime: " + message);
	}
    }

    class Handle {
    public:
	explicit Handle (Call release) : m_release (release) { }
	~Handle () {
	    if (m_value != nullptr) {
		plain<void> (m_release, m_value);
	    }
	}

	Handle (const Handle&) = delete;
	Handle& operator= (const Handle&) = delete;

	void** out () { return &m_value; }
	[[nodiscard]] void* get () const { return m_value; }

    private:
	Call m_release;
	void* m_value = nullptr;
    };
}

struct OnnxModel::Session {
    Handle env { ReleaseEnv };
    Handle options { ReleaseSessionOptions };
    Handle session { ReleaseSession };
    Handle memory { ReleaseMemory };
};

bool OnnxModel::available () { return table () != nullptr; }

OnnxModel::OnnxModel (const std::filesystem::path& file) : m_session (std::make_unique<Session> ()) {
    if (!available ()) {
	throw std::runtime_error ("ONNX Runtime (libonnxruntime.so) is not installed");
    }

    if (!std::filesystem::is_regular_file (file)) {
	throw std::runtime_error ("missing model: " + file.string ());
    }

    const int threads = std::clamp (static_cast<int> (std::thread::hardware_concurrency ()), 1, 16);

    checked (CreateEnv, LogErrors, "lwe-editor", m_session->env.out ());
    checked (CreateSessionOptions, m_session->options.out ());
    checked (SetThreads, m_session->options.get (), threads);
    checked (SetOptimizationLevel, m_session->options.get (), OptimizeAll);
    checked (
	CreateSession, m_session->env.get (), file.c_str (), static_cast<const void*> (m_session->options.get ()),
	m_session->session.out ()
    );
    checked (CreateCpuMemory, 1, 0, m_session->memory.out ());
}

OnnxModel::~OnnxModel () = default;

Tensor OnnxModel::run (const std::vector<std::pair<std::string, Tensor>>& inputs, const std::string& output) const {
    return std::move (run (inputs, std::vector { output }).front ());
}

std::vector<Tensor> OnnxModel::run (
    const std::vector<std::pair<std::string, Tensor>>& inputs, const std::vector<std::string>& outputs
) const {
    std::vector<std::unique_ptr<Handle>> values;
    std::vector<const char*> names;
    std::vector<const void*> tensors;

    for (const auto& [name, tensor] : inputs) {
	auto& value = values.emplace_back (std::make_unique<Handle> (ReleaseValue));

	checked (
	    CreateTensor, static_cast<const void*> (m_session->memory.get ()),
	    static_cast<void*> (const_cast<float*> (tensor.values.data ())), tensor.values.size () * sizeof (float),
	    tensor.shape.data (), tensor.shape.size (), FloatElements, value->out ()
	);
	names.push_back (name.c_str ());
	tensors.push_back (value->get ());
    }

    std::vector<const char*> wanted;
    std::vector<void*> results (outputs.size (), nullptr);

    wanted.reserve (outputs.size ());
    for (const std::string& output : outputs) {
	wanted.push_back (output.c_str ());
    }

    checked (
	Run, m_session->session.get (), static_cast<const void*> (nullptr), names.data (), tensors.data (),
	tensors.size (), wanted.data (), wanted.size (), results.data ()
    );

    std::vector<std::unique_ptr<Handle>> owned;
    std::vector<Tensor> made;

    for (void* result : results) {
	*owned.emplace_back (std::make_unique<Handle> (ReleaseValue))->out () = result;
    }

    for (const auto& result : owned) {
	Handle info (ReleaseShapeInfo);
	size_t count = 0;
	float* data = nullptr;
	Tensor& one = made.emplace_back ();

	checked (ShapeInfo, static_cast<const void*> (result->get ()), info.out ());
	checked (DimensionsCount, static_cast<const void*> (info.get ()), &count);
	one.shape.resize (count);
	checked (Dimensions, static_cast<const void*> (info.get ()), one.shape.data (), count);
	checked (TensorData, result->get (), reinterpret_cast<void**> (&data));

	const auto size = std::accumulate (one.shape.begin (), one.shape.end (), int64_t { 1 }, std::multiplies<> ());

	one.values.assign (data, data + size);
    }

    return made;
}
}
