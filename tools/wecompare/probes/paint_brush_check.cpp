// Checks the weight brush (AutoWeights.h paintAddDab / paintSubtractDab / paintSmoothDab) against what the real editor saved
// (editor notes section 86): paint_brush_check <baseline puppet.json> <result puppet.json> <add|sub|smooth> <bone id>
// A stroke of 13 dabs (the press and 12 mouse moves of winvm.sh drag 413 433 433 413) with size 40, hardness 100, opacity 51 on the
// layer's preview (1.3829 px per unit, centre at 615 350, the stroke shifted by -0.25 / +0.75 px, found by fitting the Add case).
// Build: g++ -std=c++20 -ffp-contract=off -Isrc -Isrc/External/json/include paint_brush_check.cpp src/WallpaperEngine/Editor/AutoWeights.cpp
// The oracle files (ringb_pose, ringb_padd, ringb_psub, ringb_psub2, ringb_psm) are the paint/ folder of the skin weight cases (SKIN_CASES)
#include <fstream>
#include <iostream>
#include <cmath>
#include <nlohmann/json.hpp>
#include <sstream>
#include "WallpaperEngine/Editor/AutoWeights.h"
using namespace WallpaperEngine::Editor;
using json = nlohmann::json;
int main (int argc, char** argv) {
    // brush <baseline.json> <result.json> <add|sub|smooth> <bone>
    json a = json::parse (std::ifstream (argv[1])), b = json::parse (std::ifstream (argv[2]));
    std::string type = argv[3]; int bone = std::atoi (argv[4]);
    std::vector<AutoWeight> w; std::vector<std::array<float,2>> p;
    for (auto& v : a["puppet"]["vertices"]) {
	AutoWeight x; std::istringstream i (v["indices"].get<std::string> ()), ws (v["weights"].get<std::string> ()), po (v["position"].get<std::string> ());
	for (int k = 0; k < 4; k++) { i >> x.bones[k]; ws >> x.weights[k]; }
	float px, py; po >> px >> py; p.push_back ({ px, py }); w.push_back (x);
    }
    const float S = 1.3829f;
    for (int k = 0; k < 13; k++) {
	WeightBrush br; br.size = 40; br.hardness = 1.0f; br.opacity = 0.51f;
	br.x = (413 - 0.25f + 20.0f * k / 12 - 615) / S; br.y = (350 - (433 + 0.75f - 20.0f * k / 12)) / S;
	if (type == "add") paintAddDab (w, p, bone, br); else if (type == "sub") paintSubtractDab (w, p, bone, br); else paintSmoothDab (w, p, br);
    }
    int bad = 0; double worst = 0;
    for (size_t v = 0; v < w.size (); v++) {
	auto& o = b["puppet"]["vertices"][v];
	std::istringstream i (o["indices"].get<std::string> ()), ws (o["weights"].get<std::string> ());
	std::map<int,double> pw, ow; int id; double wt;
	for (int k = 0; k < 4; k++) { i >> id; ws >> wt; ow[id] += wt; pw[w[v].bones[k]] += w[v].weights[k]; }
	double err = 0; for (auto& [k2, x] : pw) err = std::max (err, std::fabs (x - ow[k2])); for (auto& [k2, x] : ow) err = std::max (err, std::fabs (x - pw[k2]));
	worst = std::max (worst, err); if (err > 1e-4) bad++;
    }
    std::cout << type << " mismatches " << bad << " worst " << worst << "\n";
}
