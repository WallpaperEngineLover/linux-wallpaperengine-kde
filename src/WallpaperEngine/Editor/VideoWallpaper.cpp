#include "VideoWallpaper.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libswscale/swscale.h>
}

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperSource.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::VideoWallpaper {
namespace {
    struct FormatCloser {
	void operator() (AVFormatContext* context) const { avformat_close_input (&context); }
    };

    struct CodecFreer {
	void operator() (AVCodecContext* context) const { avcodec_free_context (&context); }
    };

    struct FrameFreer {
	void operator() (AVFrame* frame) const { av_frame_free (&frame); }
    };

    struct PacketFreer {
	void operator() (AVPacket* packet) const { av_packet_free (&packet); }
    };

    struct ScalerFreer {
	void operator() (SwsContext* context) const { sws_freeContext (context); }
    };

    using Format = std::unique_ptr<AVFormatContext, FormatCloser>;

    Format openFile (const fs::path& file) {
	AVFormatContext* raw = nullptr;

	if (avformat_open_input (&raw, file.c_str (), nullptr, nullptr) != 0) {
	    return nullptr;
	}

	Format format (raw);

	if (avformat_find_stream_info (format.get (), nullptr) < 0) {
	    return nullptr;
	}

	return format;
    }

    // the quarter turns clockwise a player shows the stream with: a phone stores what its camera sees and notes how it
    // was held
    int turnsOf (const AVStream* stream) {
	const uint8_t* matrix = nullptr;
	size_t size = 0;

#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 30, 100)
	if (const AVPacketSideData* found = av_packet_side_data_get (
		stream->codecpar->coded_side_data, stream->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX
	    )) {
	    matrix = found->data;
	    size = found->size;
	}
#else
	matrix = av_stream_get_side_data (stream, AV_PKT_DATA_DISPLAYMATRIX, &size);
#endif

	if (matrix == nullptr || size < 9 * sizeof (int32_t)) {
	    return 0;
	}

	const double angle = av_display_rotation_get (reinterpret_cast<const int32_t*> (matrix));

	return std::isfinite (angle) ? (static_cast<int> (std::lround (-angle / 90.0)) + 4) % 4 : 0;
    }

    // the size a player gives the stored picture before it turns it: pixels that are not square are stretched
    std::pair<int, int>
    stretchedSize (AVFormatContext* format, AVStream* stream, AVFrame* frame, int width, int height) {
	constexpr int64_t most = 32768;
	const AVRational pixel = av_guess_sample_aspect_ratio (format, stream, frame);

	if (pixel.num <= 0 || pixel.den <= 0) {
	    return { width, height };
	}

	const int64_t wide = pixel.num > pixel.den ? av_rescale (width, pixel.num, pixel.den) : width;
	const int64_t high = pixel.den > pixel.num ? av_rescale (height, pixel.den, pixel.num) : height;

	return std::max (wide, high) <= most ? std::pair { static_cast<int> (wide), static_cast<int> (high) }
					     : std::pair { width, height };
    }

    // swscale takes every video for BT.601 of limited range. One that does not name its colours is guessed by its size,
    // like mpv does
    void useColoursOf (const AVFrame* frame, SwsContext* scaler) {
	const bool large = frame->width >= 1280 || frame->height > 576;
	const int named = frame->colorspace != AVCOL_SPC_UNSPECIFIED ? static_cast<int> (frame->colorspace)
	    : large                                                  ? SWS_CS_ITU709
								     : SWS_CS_ITU601;

	sws_setColorspaceDetails (
	    scaler, sws_getCoefficients (named), frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0,
	    sws_getCoefficients (SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16
	);
    }

    TextureImage turned (TextureImage image, int turns) {
	if (turns == 0) {
	    return image;
	}

	const int width = image.width, height = image.height;
	TextureImage made { turns == 2 ? width : height, turns == 2 ? height : width,
			    std::vector<uint8_t> (image.rgba.size ()) };

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		const int column = turns == 1 ? height - 1 - y : turns == 2 ? width - 1 - x : y;
		const int row = turns == 1 ? x : turns == 2 ? height - 1 - y : width - 1 - x;

		std::copy_n (
		    image.rgba.begin () + (static_cast<ptrdiff_t> (y) * width + x) * 4, 4,
		    made.rgba.begin () + (static_cast<ptrdiff_t> (row) * made.width + column) * 4
		);
	    }
	}

	return made;
    }

    void writeBytes (const fs::path& path, const std::string& text) {
	std::error_code ignored;

	fs::create_directories (path.parent_path (), ignored);

	if (!Data::Utils::writeFileAtomic (path, text)) {
	    throw std::runtime_error ("cannot write " + path.string ());
	}
    }
}

Info probe (const fs::path& file) {
    Info info;
    const Format format = openFile (file);

    if (!format) {
	info.error = "not a media file FFmpeg can read";

	return info;
    }

    for (unsigned int i = 0; i < format->nb_streams; i++) {
	AVStream* stream = format->streams[i];
	const AVCodecParameters* parameters = stream->codecpar;

	if (parameters->codec_type == AVMEDIA_TYPE_AUDIO) {
	    info.hasAudio = true;
	} else if (
	    parameters->codec_type == AVMEDIA_TYPE_VIDEO && info.width == 0 && parameters->width > 0
	    && parameters->height > 0 && !(stream->disposition & AV_DISPOSITION_ATTACHED_PIC)
	) {
	    std::tie (info.width, info.height)
		= stretchedSize (format.get (), stream, nullptr, parameters->width, parameters->height);

	    if (turnsOf (stream) % 2 != 0) {
		std::swap (info.width, info.height);
	    }

	    if (const AVCodec* codec = avcodec_find_decoder (parameters->codec_id)) {
		info.codec = codec->name;
	    }

	    const AVRational rate = stream->avg_frame_rate.num > 0 ? stream->avg_frame_rate : stream->r_frame_rate;

	    info.fps = rate.den > 0 ? static_cast<double> (rate.num) / rate.den : 0.0;
	}
    }

    if (info.width == 0) {
	info.error = "no video stream";

	return info;
    }

    info.duration = format->duration > 0 ? static_cast<double> (format->duration) / AV_TIME_BASE : 0.0;
    info.ok = true;

    return info;
}

std::optional<TextureImage> frameAt (const fs::path& file, double seconds, int maxWidth) {
    const Format format = openFile (file);

    if (!format) {
	return std::nullopt;
    }

    int index = -1;

    for (unsigned int i = 0; i < format->nb_streams; i++) {
	if (format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
	    && !(format->streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
	    index = static_cast<int> (i);

	    break;
	}
    }

    if (index < 0) {
	return std::nullopt;
    }

    AVStream* stream = format->streams[index];
    const AVCodec* codec = avcodec_find_decoder (stream->codecpar->codec_id);

    if (codec == nullptr) {
	return std::nullopt;
    }

    std::unique_ptr<AVCodecContext, CodecFreer> decoder (avcodec_alloc_context3 (codec));

    if (!decoder || avcodec_parameters_to_context (decoder.get (), stream->codecpar) < 0
	|| avcodec_open2 (decoder.get (), codec, nullptr) < 0) {
	return std::nullopt;
    }

    const double duration = format->duration > 0 ? static_cast<double> (format->duration) / AV_TIME_BASE : 0.0;
    // the clock of a transport stream does not start at 0
    const double start
	= format->start_time != AV_NOPTS_VALUE ? static_cast<double> (format->start_time) / AV_TIME_BASE : 0.0;
    const double wanted = std::clamp (seconds, 0.0, std::max (0.0, duration - 0.1)), target = start + wanted;

    if (wanted > 0.0) {
	const auto timestamp = static_cast<int64_t> (target * AV_TIME_BASE);

	av_seek_frame (format.get (), -1, timestamp, AVSEEK_FLAG_BACKWARD);
	avcodec_flush_buffers (decoder.get ());
    }

    std::unique_ptr<AVPacket, PacketFreer> packet (av_packet_alloc ());
    std::unique_ptr<AVFrame, FrameFreer> frame (av_frame_alloc ()), earlier (av_frame_alloc ());
    bool got = false;
    int decoded = 0;
    // the first frame after the wanted time; a stream that never gets there gives its last decoded frame
    const auto receive = [&] {
	while (!got && avcodec_receive_frame (decoder.get (), frame.get ()) >= 0) {
	    const double at = frame->best_effort_timestamp != AV_NOPTS_VALUE
		? frame->best_effort_timestamp * av_q2d (stream->time_base)
		: 0.0;

	    decoded++;
	    got = at >= target - 0.001 || decoded > 600;

	    if (!got) {
		frame.swap (earlier);
	    }
	}
    };

    while (!got && av_read_frame (format.get (), packet.get ()) >= 0) {
	if (packet->stream_index == index && avcodec_send_packet (decoder.get (), packet.get ()) >= 0) {
	    receive ();
	}

	av_packet_unref (packet.get ());
    }

    if (!got) {
	avcodec_send_packet (decoder.get (), nullptr);
	receive ();
    }

    if (!got) {
	frame.swap (earlier);
	got = decoded > 0;
    }

    if (!got || frame->width <= 0 || frame->height <= 0) {
	return std::nullopt;
    }

    const int turns = turnsOf (stream);
    const auto [width, height] = stretchedSize (format.get (), stream, frame.get (), frame->width, frame->height);
    const double scale
	= std::min (1.0, static_cast<double> (std::max (16, maxWidth)) / (turns % 2 == 0 ? width : height));
    TextureImage image;

    image.width = std::max (2, static_cast<int> (std::lround (width * scale)) & ~1);
    image.height = std::max (2, static_cast<int> (std::lround (height * scale)) & ~1);
    image.rgba.assign (static_cast<size_t> (image.width) * image.height * 4, 0);

    std::unique_ptr<SwsContext, ScalerFreer> scaler (sws_getContext (
	frame->width, frame->height, static_cast<AVPixelFormat> (frame->format), image.width, image.height,
	AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr
    ));

    if (!scaler) {
	return std::nullopt;
    }

    useColoursOf (frame.get (), scaler.get ());

    uint8_t* destination[4] = { image.rgba.data (), nullptr, nullptr, nullptr };
    const int strides[4] = { image.width * 4, 0, 0, 0 };

    sws_scale (scaler.get (), frame->data, frame->linesize, 0, frame->height, destination, strides);

    return turned (std::move (image), turns);
}

const char* typeName (const ProjectType type) {
    switch (type) {
	case ProjectType::Web:
	    return "web";
	case ProjectType::Image:
	    return "image";
	case ProjectType::Video:
	    break;
    }

    return "video";
}

// Wallpaper Engine makes a still image wallpaper of a picture main file whatever "type" says
std::string projectType (const json& project) {
    const std::string file = stringField (project, "file", "");

    if (Data::Parsers::ProjectParser::typeOfFile (file) == Data::Model::Project::Type_StillImage) {
	return "image";
    }

    return Data::Utils::lowerCase (stringField (project, "type", ""));
}

json projectJson (const Settings& settings) {
    json project = {
	{ "contentrating", settings.contentRating },
	{ "description", settings.description },
	{ "file", settings.file },
	{ "general",
	  { { "properties",
	      { { "schemecolor",
		  { { "order", 0 },
		    { "text", "ui_browse_properties_scheme_color" },
		    { "type", "color" },
		    { "value", settings.schemeColor } } } } } } },
	{ "tags", settings.tags },
	{ "title", settings.title },
	{ "type", typeName (settings.type) },
	{ "version", 1 },
	{ "visibility", "public" },
    };

    if (!settings.preview.empty ()) {
	project["preview"] = settings.preview;
    }

    for (const auto& [key, value] :
	 { std::pair { "ratingviolence", &settings.violence }, std::pair { "ratingsex", &settings.sexualContent } }) {
	if (!value->empty ()) {
	    project[key] = *value;
	}
    }

    return project;
}

std::optional<Settings> readSettings (const fs::path& folder) {
    std::error_code error;

    if (!fs::is_regular_file (folder / "project.json", error)) {
	return std::nullopt;
    }

    json project;

    try {
	const auto bytes = readBytes (folder / "project.json");

	project = parseAssetJson (bytes);
    } catch (const std::exception&) {
	return std::nullopt;
    }

    const std::string name = projectType (project);
    const auto types = { ProjectType::Video, ProjectType::Web, ProjectType::Image };
    const auto type = std::ranges::find (types, name, typeName);

    if (type == types.end ()) {
	return std::nullopt;
    }

    Settings settings;

    settings.type = *type;

    settings.title = stringField (project, "title", folder.filename ().string ());
    settings.description = stringField (project, "description", "");
    settings.contentRating = stringField (project, "contentrating", "Everyone");
    settings.violence = stringField (project, "ratingviolence", "");
    settings.sexualContent = stringField (project, "ratingsex", "");
    settings.file = stringField (project, "file", "");
    settings.preview = stringField (project, "preview", "");

    for (const auto& tag : listField (project, "tags")) {
	if (tag.is_string ()) {
	    settings.tags.push_back (tag.get<std::string> ());
	}
    }

    if (const json* color = objectAt (project, { "general", "properties", "schemecolor" })) {
	settings.schemeColor = stringField (*color, "value", settings.schemeColor);
    }

    return settings;
}

void writeSettings (const fs::path& folder, const Settings& settings) {
    json project = json::object ();
    std::error_code error;

    if (fs::is_regular_file (folder / "project.json", error)) {
	const auto bytes = readBytes (folder / "project.json");

	project = parseAssetJson (bytes);

	if (!project.is_object ()) {
	    project = json::object ();
	}
    }

    const json fresh = projectJson (settings);

    for (const char* key : { "contentrating", "description", "file", "tags", "title" }) {
	project[key] = fresh[key];
    }

    for (const char* key : { "ratingviolence", "ratingsex" }) {
	if (fresh.contains (key)) {
	    project[key] = fresh[key];
	} else {
	    project.erase (key);
	}
    }

    // the library spells it "Web" and "Video" as often as "web": a type that already means the same is left as it is
    {
	const std::string current = Data::Utils::lowerCase (stringField (project, "type"));

	if (current != typeName (settings.type)) {
	    project["type"] = typeName (settings.type);
	}
    }

    if (settings.preview.empty ()) {
	project.erase ("preview");
    } else {
	project["preview"] = settings.preview;
    }

    // the scheme colour keeps whatever else its property has (order, text), only the value is the editor's
    if (!project.contains ("general") || !project["general"].is_object ()) {
	project["general"] = fresh["general"];
    } else {
	json& properties = project["general"]["properties"];

	if (!properties.is_object ()) {
	    properties = json::object ();
	}

	if (!properties.contains ("schemecolor") || !properties["schemecolor"].is_object ()) {
	    properties["schemecolor"] = fresh["general"]["properties"]["schemecolor"];
	}

	properties["schemecolor"]["value"] = settings.schemeColor;
    }

    for (const char* key : { "version", "visibility" }) {
	if (!project.contains (key)) {
	    project[key] = fresh[key];
	}
    }

    writeBytes (folder / "project.json", writeStyled (project));
}

void copyFile (const fs::path& from, const fs::path& to) {
    std::error_code error;

    // the file itself was chosen, a link to it still becomes a file of its own
    if (!fs::is_symlink (to, error) && fs::exists (to, error)
	&& fs::canonical (from, error) == fs::canonical (to, error)) {
	return;
    }

    // the file's own name can be as long as names can be, without room for the ending
    const fs::path partial = to.parent_path () / (shortName (to.filename ().string ()) + ".partial");

    fs::create_directories (to.parent_path (), error);
    fs::remove (partial, error);

    // written aside: a full disk leaves the old file, and a link at the target is replaced, not written through
    try {
	fs::copy_file (from, partial);
	// a locked Workshop file is read-only, the copy is the user's to edit
	fs::permissions (partial, fs::perms::owner_write, fs::perm_options::add, error);
	fs::rename (partial, to);
    } catch (...) {
	fs::remove (partial, error);

	throw;
    }
}

fs::path createProject (const fs::path& workspace, const fs::path& video, Settings settings) {
    std::error_code error;

    if (!fs::is_regular_file (video, error)) {
	throw std::runtime_error ("there is no video file " + video.string ());
    }

    const std::string name = shortName (video.stem ().string ()) + video.extension ().string ();

    if (!plainName (name)) {
	throw std::runtime_error ("the video's file name is not usable");
    }

    if (settings.title.empty ()) {
	settings.title = video.stem ().string ();
    }

    fs::create_directories (workspace);

    const fs::path folder = WallpaperSource::newProjectPath (settings.title, workspace);

    fs::create_directories (folder);

    try {
	copyFile (video, folder / name);
	settings.file = name;
	writeSettings (folder, settings);
    } catch (...) {
	fs::remove_all (folder, error);

	throw;
    }

    return folder;
}

void exportFolder (const fs::path& projectFolder, const fs::path& outFolder) {
    std::error_code error;

    if (fs::exists (outFolder, error)) {
	throw std::runtime_error (outFolder.string () + " exists already");
    }

    const auto settings = readSettings (projectFolder);

    if (!settings || settings->type == ProjectType::Web || !staysInside (settings->file)
	|| !fs::is_regular_file (projectFolder / settings->file, error)) {
	throw std::runtime_error (
	    settings && settings->type == ProjectType::Image ? "the project has no picture file"
							     : "the project has no video file"
	);
    }

    fs::create_directories (outFolder);

    try {
	const std::string project = readText (projectFolder / "project.json");
	std::set<std::string> pictures = WallpaperSource::propertyPictures (parseAssetJson (project));

	copyFile (projectFolder / settings->file, outFolder / settings->file);
	writeBytes (outFolder / "project.json", project);

	if (staysInside (settings->preview)) {
	    pictures.insert (settings->preview);
	}

	// a picture may be its own preview, it is copied already
	pictures.erase (settings->file);

	for (const std::string& picture : pictures) {
	    if (fs::is_regular_file (projectFolder / picture, error)) {
		copyFile (projectFolder / picture, outFolder / picture);
	    }
	}
    } catch (...) {
	fs::remove_all (outFolder, error);

	throw;
    }
}
}
