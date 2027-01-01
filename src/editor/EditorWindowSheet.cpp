#include "EditorWindow.h"

#include <QFile>
#include <QImage>
#include <iostream>

#include "EditorHelpers.h"
#include "PsdImport.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ExrFile.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/PictureMaps.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetFile.h"
#include "WallpaperEngine/Editor/SheetDepth.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

using nlohmann::json;

namespace Sheet = WallpaperEngine::Editor;

namespace Editor {
namespace {
    using Editor::pngOf;

    json uvOf (float u, float v) { return { { "x", u }, { "y", v } }; }

    json rectOf (const Sheet::SheetRect& r) {
	return { { "x", r.x }, { "y", r.y }, { "width", r.width }, { "height", r.height } };
    }

    Sheet::SheetRect rectFrom (const json& r) {
	return { r.value ("x", 0), r.value ("y", 0), r.value ("width", 0), r.value ("height", 0) };
    }

    std::vector<uint8_t> pngOf (const Sheet::TextureImage& picture) { return pngOf (imageFromTexture (picture)); }

    std::vector<uint8_t> pngOf (const Sheet::SeparationMask& mask) {
	return pngOf (
	    QImage (mask.alpha.data (), mask.width, mask.height, mask.width, QImage::Format_Grayscale8).copy ()
	);
    }

    std::optional<Sheet::SeparationMask> maskOf (const std::vector<uint8_t>& bytes) {
	QImage image = QImage::fromData (bytes.data (), static_cast<int> (bytes.size ()));

	if (image.isNull ()) {
	    return std::nullopt;
	}

	image = image.convertToFormat (QImage::Format_Grayscale8);

	Sheet::SeparationMask mask { image.width (), image.height (), {} };

	for (int y = 0; y < image.height (); y++) {
	    const uchar* line = image.constScanLine (y);

	    mask.alpha.insert (mask.alpha.end (), line, line + image.width ());
	}

	return mask;
    }

    json settingsJson (const Sheet::AiSeparationSettings& settings) {
	return { { "autoAnalyze", true },
		 { "automaticpaintprompts", settings.automaticPrompts },
		 { "detail", settings.detail },
		 { "detailsensitivity", settings.detailSensitivity },
		 { "fillGaps", settings.fillGaps },
		 { "maskBias", settings.maskBias },
		 { "maskInfluence", settings.maskInfluence },
		 { "maskQuality", 1 },
		 { "maskSmoothing", settings.smoothing } };
    }

    Sheet::AiSeparationSettings settingsFrom (const json& node, Sheet::AiSeparationSettings settings) {
	settings.automaticPrompts = Sheet::boolField (node, "automaticpaintprompts", settings.automaticPrompts);
	settings.detail = Sheet::intField (node, "detail", settings.detail);
	settings.detailSensitivity = Sheet::intField (node, "detailsensitivity", settings.detailSensitivity);
	settings.fillGaps = Sheet::intField (node, "fillGaps", settings.fillGaps);
	settings.maskBias = Sheet::intField (node, "maskBias", settings.maskBias);
	settings.maskInfluence = Sheet::intField (node, "maskInfluence", settings.maskInfluence);
	settings.smoothing = Sheet::intField (node, "maskSmoothing", settings.smoothing);

	return settings;
    }

    // `editor.charactersheet` of the sheet's texture json: the keys WE 2.9's finishCharacterSheetCreation writes, plus
    // the cut itself (`lwecut`), so that an update does not depend on the models

    json metadataOf (
	const PuppetSheetJob& job, const Sheet::CharacterSheet& sheet, int width, int height, const std::string& output,
	const std::string& source, const std::string& folder, bool depth, const std::map<std::string, int>& boneOf
    ) {
	json made = { { "version", 1 },
		      { "source", source },
		      { "output", output },
		      { "width", width },
		      { "height", height },
		      { "sheetwidth", sheet.image.width },
		      { "sheetheight", sheet.image.height },
		      { "nextlimbid", job.nextLimbId },
		      { "settings", settingsJson (job.settings) } };

	made["puppet"]["origin"]
	    = uvOf (static_cast<float> (sheet.image.width) * -0.5f, static_cast<float> (sheet.image.height) * 0.5f);

	if (const auto root = boneOf.find ("sheet_body"); root != boneOf.end ()) {
	    made["puppet"]["rootboneid"] = std::to_string (root->second);
	}

	if (depth) {
	    made["sourcedepthmap"] = folder + "/source_depth.exr";
	    made["depthmap"] = folder + "/" + std::filesystem::path (output).stem ().string () + "_depth.exr";
	}

	json list = json::array ();

	for (const auto& saved : job.saved) {
	    const auto& limb = saved.limb;
	    const auto bone = boneOf.find (limb.id);
	    json item = { { "id", limb.id },
			  { "parent", limb.id == "sheet_body" ? std::string ("0") : limb.parent },
			  { "name", limb.name },
			  { "background", limb.background },
			  { "boneid",
			    bone != boneOf.end () && limb.id != "sheet_body" ? json (std::to_string (bone->second))
									     : json () } };

	    if (limb.id == "sheet_body") {
		item["smoothjointweights"] = json ();
	    } else {
		item["smoothjointweights"] = limb.smoothJointWeights;
		item["underlapamount"] = saved.underlap;
		item["state"] = saved.state.is_object () ? saved.state : json::object ();

		if (!saved.cut.alpha.empty ()) {
		    item["mask"] = folder + "/" + limb.id + ".png";
		    item["lwecut"] = folder + "/" + limb.id + "_cut.png";
		}

		if (!saved.underlapMask.empty ()) {
		    item["underlapmask"] = folder + "/" + limb.id + "_underlap.png";
		}
	    }

	    for (const auto& p : sheet.placements) {
		if (p.id != limb.id) {
		    continue;
		}

		item["packing"] = { { "source", rectOf (p.source) }, { "destination", rectOf (p.destination) } };

		if (p.anchor) {
		    item["packing"]["anchor"]["sheet"] = uvOf ((*p.anchor)[2], (*p.anchor)[3]);
		}

		if (limb.pivot && p.pivot) {
		    item["pivot"] = { { "source", uvOf ((*limb.pivot)[0], (*limb.pivot)[1]) },
				      { "sheet", uvOf ((*p.pivot)[0], (*p.pivot)[1]) } };
		}

		if (limb.id == "sheet_body" && p.anchor) {
		    made["puppet"]["root"] = { { "source", uvOf ((*p.anchor)[0], (*p.anchor)[1]) },
					       { "sheet", uvOf ((*p.anchor)[2], (*p.anchor)[3]) } };
		}
	    }

	    list.push_back (std::move (item));
	}

	made["limbs"] = std::move (list);

	return made;
    }
}

std::optional<json> EditorWindow::puppetSheetOf (int id) const {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	return std::nullopt;
    }

    const auto bytes = currentFile ("materials/" + name.toStdString () + ".tex-json");

    if (!bytes) {
	return std::nullopt;
    }

    const json settings = json::parse (bytes->begin (), bytes->end (), nullptr, false);

    if (!settings.is_object () || !settings.contains ("editor") || !settings["editor"].is_object ()
	|| !settings["editor"].contains ("charactersheet") || !settings["editor"]["charactersheet"].is_object ()) {
	return std::nullopt;
    }

    return settings["editor"]["charactersheet"];
}

std::optional<PuppetSheetJob> EditorWindow::puppetSheetToUpdate (int id) {
    const auto meta = puppetSheetOf (id);

    if (!meta || !meta->contains ("limbs") || !(*meta)["limbs"].is_array ()) {
	return std::nullopt;
    }

    const auto sourceBytes = currentFile (Sheet::stringField (*meta, "source"));

    if (!sourceBytes) {
	return std::nullopt;
    }

    QImage picture = QImage::fromData (sourceBytes->data (), static_cast<int> (sourceBytes->size ()));

    if (picture.isNull ()) {
	return std::nullopt;
    }

    PuppetSheetJob job;

    job.update = true;
    job.source = textureFromImage (picture);
    job.nextLimbId = meta->value ("nextlimbid", 1);
    job.settings = settingsFrom (meta->value ("settings", json::object ()), job.settings);

    for (const auto& item : (*meta)["limbs"]) {
	PuppetSheetDialog::SavedLimb saved;

	saved.limb.id = Sheet::stringField (item, "id");

	// its files are named after it
	if (!Sheet::plainName (saved.limb.id)) {
	    return std::nullopt;
	}

	// WE writes the body's parent as "0" and its unused settings as null
	saved.limb.parent = saved.limb.id == "sheet_body" ? std::string () : Sheet::stringField (item, "parent");
	saved.limb.name = Sheet::stringField (item, "name");
	saved.limb.background = Sheet::boolField (item, "background");
	saved.limb.smoothJointWeights = Sheet::boolField (item, "smoothjointweights", true);
	saved.underlap = item.value ("underlapamount", 50);
	saved.state = item.contains ("state") && item["state"].is_object () ? item["state"] : json::object ();

	if (item.contains ("pivot") && item["pivot"].is_object () && item["pivot"].contains ("source")) {
	    const json& uv = item["pivot"]["source"];

	    saved.limb.pivot = std::array<float, 2> { uv.value ("x", 0.0f), uv.value ("y", 0.0f) };
	}

	if (const std::string path = Sheet::stringField (item, "underlapmask"); !path.empty ()) {
	    if (const auto bytes = currentFile (path)) {
		if (const auto mask = maskOf (*bytes)) {
		    saved.underlapMask = mask->alpha;
		}
	    }
	}

	// before `lwecut` this editor kept the cut in `mask`
	const std::string mask = Sheet::stringField (item, "mask");
	const bool older = mask.ends_with ("_mask.png");

	if (const auto bytes = older ? std::nullopt : currentFile (mask)) {
	    if (const QImage painted = QImage::fromData (bytes->data (), static_cast<int> (bytes->size ()));
		!painted.isNull ()) {
		saved.marks = Sheet::marksOfPicture (textureFromImage (painted));
	    }
	}

	if (const std::string path = older ? mask : Sheet::stringField (item, "lwecut"); !path.empty ()) {
	    if (const auto bytes = currentFile (path)) {
		if (const auto mask = maskOf (*bytes)) {
		    saved.cut = *mask;
		}
	    }
	}

	if (item.contains ("packing") && item["packing"].is_object ()) {
	    job.layout.push_back (
		{ saved.limb.id,
		  rectFrom (item["packing"].value ("source", json::object ())),
		  rectFrom (item["packing"].value ("destination", json::object ())),
		  {},
		  {} }
	    );
	}

	job.saved.push_back (std::move (saved));
    }

    job.layoutWidth = meta->value ("sheetwidth", 0);
    job.layoutHeight = meta->value ("sheetheight", 0);

    return job;
}

namespace {
    // a sheet puppet of the original's editor: its metadata has the bone of every limb
    void nameSheetJoints (PuppetWarpDialog::Settings& settings, const json& meta) {
	if (settings.boneIds.size () != settings.joints.size ()) {
	    return;
	}

	settings.placed.resize (settings.joints.size ());

	for (const auto& limb : meta.value ("limbs", json::array ())) {
	    const auto bone
		= std::ranges::find (settings.boneIds, std::atoi (Sheet::stringField (limb, "boneid", "0").c_str ()));
	    const auto number = Sheet::sheetLimbNumber (Sheet::stringField (limb, "id"));

	    if (number && bone != settings.boneIds.end ()) {
		settings.placed[static_cast<size_t> (bone - settings.boneIds.begin ())].source = *number;
	    }
	}
    }
}

// the layer goes on with another picture: its own material shows it, the crop of the old one no longer counts
void EditorWindow::giveTexture (int id, const std::string& name, const WallpaperEngine::Editor::TextureImage& image) {
    const std::string modelPath = Sheet::stringField (*m_project->scene ().object (id), "image");
    json model = projectJson (modelPath);
    const std::string materialPath = Sheet::stringField (model, "material");
    json material = projectJson (materialPath);

    if (Sheet::firstPass (material) == nullptr) {
	throw std::runtime_error ("the layer's material is not one of the project's");
    }

    for (auto& [path, bytes] : Sheet::textureFiles (name, image, Sheet::importedImageOptions (), "")) {
	editProjectFile (path, std::move (bytes));
    }

    for (const char* key : { "cropoffset", "width", "height" }) {
	model.erase (key);
    }

    model["autosize"] = true;
    material["passes"][0]["textures"] = json::array ({ name });

    editProjectJson (materialPath, material);
    editProjectJson (modelPath, model);
}

int EditorWindow::applyPuppetSheet (int id, const PuppetSheetJob& job, QString* error) {
    const auto fail = [error] (const std::string& message) {
	if (error != nullptr) {
	    *error = QString::fromStdString (message);
	}

	return -1;
    };
    const QString textureName = layerTextureName (id);
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    const auto picture = job.source ? job.source : layerTexture (id);
    auto before = job.update ? puppetWarpSettings (id) : std::nullopt;

    if (object == nullptr || textureName.isEmpty () || !picture) {
	return fail ("the layer has no texture");
    }

    if (before) {
	nameSheetJoints (*before, puppetSheetOf (id).value_or (json::object ()));
    }

    std::vector<Sheet::SheetLimb> limbs;

    limbs.reserve (job.saved.size ());
    for (const auto& saved : job.saved) {
	limbs.push_back (saved.limb);
    }

    // a locked mesh lies on the old sheet: the limbs keep their places (WE's locked layout)
    std::optional<Sheet::LockedSheet> locked;

    if (job.update && before && !before->mesh.empty () && job.layoutWidth > 0 && job.layoutHeight > 0) {
	locked = Sheet::LockedSheet { job.layoutWidth, job.layoutHeight, job.layout };
    }

    std::string message;
    const auto sheet = Sheet::packSheet (job.sources, &message, locked ? &*locked : nullptr);

    if (!sheet) {
	return fail (message.empty () ? "Failed to pack texture sheet." : message);
    }

    const int padding = before ? before->padding : PuppetWarpDialog::Settings ().padding;
    const auto puppet = Sheet::sheetPuppet (limbs, *sheet, picture->width, picture->height, &message, padding);

    if (!puppet) {
	return fail (message);
    }

    const Sheet::UndoStep step (m_project->scene ());

    try {
	const std::string name
	    = job.update ? textureName.toStdString () : freeTextureName (textureName.toStdString () + "_sheet");
	// WE keeps the source as the layer's picture in materials/ and the sheet's files in a folder named after it
	std::string sourcePath = "materials/" + textureName.toStdString () + ".png";

	if (job.update) {
	    if (const auto meta = puppetSheetOf (id)) {
		sourcePath = Sheet::stringField (*meta, "source", sourcePath);
	    }
	}

	const std::string folder = "editor/charactersheets/" + std::filesystem::path (sourcePath).filename ().string ();

	if (job.update) {
	    editTexture (name, puppet->sheet, Sheet::importedImageOptions ());
	} else {
	    giveTexture (id, name, puppet->sheet);
	}

	m_project->scene ().setProperty (
	    id, "size", json (std::to_string (puppet->sheet.width) + " " + std::to_string (puppet->sheet.height))
	);

	if (!currentFile (sourcePath)) {
	    editProjectFile (sourcePath, pngOf (*picture));
	}

	for (const auto& saved : job.saved) {
	    if (!saved.cut.alpha.empty ()) {
		editProjectFile (
		    folder + "/" + saved.limb.id + ".png",
		    pngOf (Sheet::pictureOfMarks (saved.marks, saved.cut.width, saved.cut.height))
		);
		editProjectFile (folder + "/" + saved.limb.id + "_cut.png", pngOf (saved.cut));
	    }

	    if (!saved.underlapMask.empty () && saved.cut.width > 0) {
		editProjectFile (
		    folder + "/" + saved.limb.id + "_underlap.png",
		    pngOf (Sheet::SeparationMask { saved.cut.width, saved.cut.height, saved.underlapMask })
		);
	    }
	}

	bool withDepth = false;

	if (Sheet::PictureMaps::available (m_assets.toStdString ())) {
	    Sheet::SheetDepthInput input;

	    input.width = picture->width;
	    input.height = picture->height;
	    input.sourceDepth = Sheet::PictureMaps::depthField (m_assets.toStdString (), *picture);
	    input.sheet = sheet->image;
	    input.placements = sheet->placements;

	    for (const auto& source : job.sources) {
		const auto own = job.fills.find (source.id);

		input.images.push_back (
		    { source.id, source.image,
		      own != job.fills.end () ? own->second : std::vector<Sheet::TextureImage> {} }
		);
	    }

	    if (const auto sheetDepth = Sheet::sheetDepth (input, &message)) {
		editProjectFile (folder + "/source_depth.exr", Sheet::ExrFile::encode (input.sourceDepth));
		editProjectFile (folder + "/" + name + "_depth.exr", Sheet::ExrFile::encode (*sheetDepth));
		withDepth = true;
	    }
	}

	// the joints added by hand keep their weights, moved from where their limb lay on the old sheet
	Sheet::SheetMove move;

	move.margin = std::clamp (padding, 0, 200) + 2;
	move.locked = locked.has_value ();

	if (job.update && job.layoutWidth > 0 && job.layoutHeight > 0) {
	    move.oldCorner
		= { static_cast<float> (job.layoutWidth) * -0.5f, static_cast<float> (job.layoutHeight) * 0.5f };
	    move.newCorner
		= { static_cast<float> (sheet->image.width) * -0.5f, static_cast<float> (sheet->image.height) * 0.5f };

	    for (const auto& placement : sheet->placements) {
		if (std::ranges::find (job.layout, placement.id, &Sheet::SheetPlacement::id) == job.layout.end ()) {
		    move.added.push_back (placement.destination);
		}
	    }

	    for (const auto& old : job.layout) {
		const auto now = std::ranges::find (sheet->placements, old.id, &Sheet::SheetPlacement::id);

		if (now != sheet->placements.end () && old.destination.width > 0 && old.destination.height > 0
		    && now->destination.width > 0 && now->destination.height > 0) {
		    move.limbs[old.id] = { old.destination, now->destination };
		}
	    }
	}

	auto warp = PsdImport::settingsOf (*puppet, std::string (), before ? &*before : nullptr, &move);

	warp.psd = json ();

	// WE gives the limbs their ids in order and the root the last one
	if (before) {
	    warp.boneIds
		= Sheet::PuppetFile::bonesIds (warp.boneIds, warp.joints.size (), m_project->scene ().nextId ());
	} else {
	    warp.boneIds.clear ();

	    for (size_t b = 0; b < warp.joints.size (); b++) {
		const size_t place = b == 0 ? warp.joints.size () - 1 : b - 1;

		warp.boneIds.push_back (m_project->scene ().nextId () + static_cast<int> (place));
	    }
	}

	const std::string settingsPath = "materials/" + name + ".tex-json";
	json settings = json::object ();

	if (const auto current = currentFile (settingsPath)) {
	    settings = json::parse (current->begin (), current->end (), nullptr, false);

	    if (!settings.is_object ()) {
		settings = json::object ();
	    }
	}

	// the bone of each limb: the root is the body's, the others carry the limb's number (SheetPuppet)
	std::map<std::string, int> boneOf;

	for (size_t b = 0; b < puppet->bones.size (); b++) {
	    if (b == 0) {
		boneOf["sheet_body"] = warp.boneIds.front ();

		continue;
	    }

	    for (const auto& saved : job.saved) {
		if (Sheet::sheetLimbNumber (saved.limb.id) == puppet->bones[b].source) {
		    boneOf[saved.limb.id] = warp.boneIds[b];
		}
	    }
	}

	settings.erase ("nonpoweroftwo");
	settings["editor"]["charactersheet"] = metadataOf (
	    job, *sheet, picture->width, picture->height, "materials/" + name + ".png", sourcePath, folder, withDepth,
	    boneOf
	);

	editProjectJson (settingsPath, settings);

	QString failure;

	if (!applyPuppetWarp (id, warp, &failure)) {
	    rollBackTo (step.depth ());

	    return fail (failure.toStdString ());
	}

	m_selected = id;
	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	rollBackTo (step.depth ());

	return fail (failure.what ());
    }
}

// tools/wecompare/probes/sheet_case.py: the editor's whole Puppet Sheet flow on cuts WE's editor made (its foreground,
// rebuilt background and depth fill mask per limb), saved as a project to compare with WE's
bool runSheetCase (EditorWindow& window, const std::filesystem::path& folder) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "sheet case: " << what << std::endl;

	return false;
    };
    const auto picture = [&folder] (const std::string& name) -> std::optional<Sheet::TextureImage> {
	const QImage loaded (QString::fromStdString ((folder / name).string ()));

	return loaded.isNull () ? std::nullopt : std::optional (textureFromImage (loaded));
    };
    QFile caseFile (QString::fromStdString ((folder / "case.json").string ()));
    const json request = caseFile.open (QIODevice::ReadOnly)
	? json::parse (caseFile.readAll ().toStdString (), nullptr, false)
	: json ();
    const auto source = picture (request.value ("source", std::string ("src.png")));

    if (request.is_discarded () || !source) {
	return fail ("no case.json or source picture");
    }

    window.newProject (source->width, source->height);

    QString error;
    const int layer = window.addImageFile (
	QString::fromStdString ((folder / request.value ("source", std::string ("src.png"))).string ()), &error
    );
    const auto image = layer >= 0 ? window.layerTextureOf (layer) : std::nullopt;

    if (!image) {
	return fail ("no image layer: " + error.toStdString ());
    }

    PuppetSheetDialog dialog (*image, nullptr, window.assetsFolder ());
    std::vector<int> nodes { 0 };

    for (const json& limb : request.value ("limbs", json::array ())) {
	const int index = dialog.addLimb (
	    nodes.at (limb.value ("parent", size_t { 0 })), QString::fromStdString (limb.value ("name", std::string ()))
	);
	const auto foreground = picture (limb.at ("foreground").get<std::string> ());
	const auto background = picture (limb.at ("background").get<std::string> ());
	const auto fill = picture (limb.at ("fill").get<std::string> ());

	if (!foreground || !background || !fill) {
	    return fail ("missing cut pictures of " + limb.value ("name", std::string ()));
	}

	Sheet::SeparationMask cut { foreground->width, foreground->height, {} };
	Sheet::SheetLayers layers { *foreground, *background, {} };

	for (size_t k = 0; k < foreground->rgba.size () / 4; k++) {
	    cut.alpha.push_back (foreground->rgba[k * 4 + 3]);
	    layers.fill.push_back (fill->rgba[k * 4 + 3]);
	}

	if (!dialog.separate (index, cut, layers)) {
	    return fail ("cut refused: " + limb.value ("name", std::string ()));
	}

	if (limb.contains ("pivot")) {
	    dialog.setPivot (index, { limb["pivot"][0].get<float> (), limb["pivot"][1].get<float> () });
	}

	nodes.push_back (index);
    }

    PuppetSheetJob job;

    job.sources = dialog.sources ();
    job.saved = dialog.saved ();
    job.fills = dialog.depthFills ();
    job.nextLimbId = dialog.nextLimbId ();

    for (size_t i = 0; i < nodes.size (); i++) {
	const json& limbs = request["limbs"];

	if (i > 0 && limbs[i - 1].contains ("state")) {
	    job.saved[static_cast<size_t> (nodes[i])].state = limbs[i - 1]["state"];
	}
    }

    if (window.applyPuppetSheet (layer, job, &error) < 0) {
	return fail ("apply: " + error.toStdString ());
    }

    return window.saveAs (folder / "ours", &error) || fail ("save: " + error.toStdString ());
}

// tools/wecompare/probes/puppet_case.py: every puppet of a project of the original's editor, read and applied again,
// against its source compiled as it is
bool runPuppetCase (EditorWindow& window, const std::filesystem::path& folder) {
    QString error;

    if (!window.openFolder (folder, &error)) {
	std::cerr << "puppet case: " << error.toStdString () << std::endl;

	return false;
    }

    const json objects = window.project ()->scene ().root ().value ("objects", json::array ());
    bool same = true;

    for (const json& object : objects) {
	const json model = json::parse (window.projectFileText (Sheet::stringField (object, "image")), nullptr, false);
	const std::string mdl = Sheet::stringField (model, "puppet");
	const json source
	    = json::parse (window.projectFileText (Sheet::PuppetFile::pathFor (mdl)), nullptr, false, true);
	const int id = Sheet::intField (object, "id", -1);
	const auto image = source.is_object () ? window.layerTextureOf (id) : std::nullopt;

	if (!image) {
	    continue;
	}

	const std::vector<uint8_t> alpha = Sheet::sheetAlpha (*image);

	try {
	    const Sheet::PuppetPicture picture { image->width, image->height, alpha.data () };
	    const auto wanted = Sheet::compilePuppet (source, &picture);
	    QStringList left;
	    const auto settings = window.puppetWarpSettings (id, &left);

	    if (!settings || !window.applyPuppetWarp (id, *settings, &error)) {
		throw std::runtime_error ("not applied: " + (left.join (", ") + error).toStdString ());
	    }

	    const std::string made = window.projectFileText (mdl);
	    size_t differ = 0;

	    for (size_t i = 0; i < std::min (made.size (), wanted.size ()); i++) {
		differ += static_cast<uint8_t> (made[i]) != wanted[i] ? 1 : 0;
	    }

	    if (differ != 0 || made.size () != wanted.size ()) {
		const auto keep = [&folder, &mdl] (const char* suffix, const void* bytes, size_t size) {
		    QFile file (QString::fromStdString ((folder / (mdl + suffix)).string ()));

		    if (file.open (QIODevice::WriteOnly)) {
			file.write (static_cast<const char*> (bytes), static_cast<qint64> (size));
		    }
		};

		keep (".wanted", wanted.data (), wanted.size ());
		keep (".made", made.data (), made.size ());
	    }

	    std::cout << mdl << ": " << wanted.size () << " / " << made.size () << " bytes, " << differ << " differ, "
		      << settings->joints.size () << " bones" << (left.isEmpty () ? "" : ", left: ")
		      << left.join (", ").toStdString () << std::endl;
	    same = same && differ == 0 && made.size () == wanted.size ();
	} catch (const std::exception& failure) {
	    std::cout << mdl << ": " << failure.what () << std::endl;
	    same = false;
	}
    }

    return same;
}
}
