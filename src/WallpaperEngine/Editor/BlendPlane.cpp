#include "BlendPlane.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace WallpaperEngine::Editor {
namespace {
    constexpr double GRID = 0.25;
    constexpr double ZERO_REACH = 0.005;

    double single (double value) {
	const double rounded = static_cast<float> (value);

	return rounded == 0.0 ? 0.0 : rounded;
    }

    double numberIn (const nlohmann::json& parameter, const char* key, double fallback) {
	const auto it = parameter.is_object () ? parameter.find (key) : parameter.end ();

	return parameter.is_object () && it != parameter.end () && it->is_number () ? single (it->get<double> ())
										    : fallback;
    }

    bool same (const BlendPlace& a, const BlendPlace& b) {
	return single (a.first) == single (b.first) && single (a.second) == single (b.second);
    }
}

double BlendRange::share (double value) const {
    return (std::clamp (value, minimum, maximum) - minimum) / (maximum - minimum);
}

double BlendRange::at (double share) const { return minimum + (maximum - minimum) * std::clamp (share, 0.0, 1.0); }

BlendRange blendRange (const nlohmann::json& parameter) {
    BlendRange range { numberIn (parameter, "minimum", 0.0), numberIn (parameter, "maximum", 1.0) };

    if (!std::isfinite (range.minimum) || !std::isfinite (range.maximum)) {
	return {};
    }

    if (range.maximum < range.minimum) {
	std::swap (range.minimum, range.maximum);
    }

    if (range.maximum == range.minimum) {
	range.maximum = range.minimum + 1.0;
    }

    return range;
}

double blendDefault (const nlohmann::json& parameter) {
    const BlendRange range = blendRange (parameter);

    return std::clamp (numberIn (parameter, "default", 0.0), range.minimum, range.maximum);
}

double blendSnap (double value, const BlendRange& range, bool grid) {
    const double first = std::ceil (range.minimum / GRID) * GRID;
    const double last = std::floor (range.maximum / GRID) * GRID;

    if (grid && first <= last) {
	// halves go up, also below zero
	return single (std::clamp (std::floor (value / GRID + 0.5) * GRID, first, last));
    }

    const bool sticks = range.minimum <= 0.0 && range.maximum >= 0.0
	&& std::abs (value) <= (range.maximum - range.minimum) * ZERO_REACH;

    return sticks ? 0.0 : single (value);
}

double freeThreshold (const nlohmann::json& parameter, const std::vector<double>& taken) {
    const BlendRange range = blendRange (parameter);
    const std::array wanted { blendDefault (parameter), range.maximum, range.minimum, range.at (0.5) };

    for (const double value : wanted) {
	if (std::ranges::none_of (taken, [value] (double other) { return single (other) == single (value); })) {
	    return single (value);
	}
    }

    std::vector<double> inside;

    std::ranges::copy_if (taken, std::back_inserter (inside), [&range] (double value) {
	return value >= range.minimum && value <= range.maximum;
    });
    std::ranges::sort (inside);
    inside.push_back (range.maximum);

    double low = range.minimum, widest = -1.0, before = range.minimum;

    for (const double value : inside) {
	if (value - before > widest) {
	    low = before;
	    widest = value - before;
	}

	before = value;
    }

    return single (low + widest * 0.5);
}

BlendPlace freeBlendPlace (
    const nlohmann::json& parameterX, const nlohmann::json& parameterY, const std::vector<BlendPlace>& taken
) {
    const BlendRange x = blendRange (parameterX), y = blendRange (parameterY);
    const BlendPlace middle { blendDefault (parameterX), blendDefault (parameterY) };
    const std::array<BlendPlace, 7> wanted { {
	middle,
	{ x.maximum, middle.second },
	{ middle.first, y.maximum },
	{ x.minimum, middle.second },
	{ middle.first, y.minimum },
	{ x.maximum, y.maximum },
	{ x.minimum, y.minimum },
    } };
    const auto isFree = [&taken] (const BlendPlace& place) {
	return std::ranges::none_of (taken, [&place] (const BlendPlace& other) { return same (other, place); });
    };

    for (const BlendPlace& place : wanted) {
	if (isFree (place)) {
	    return place;
	}
    }

    size_t steps = 4;

    while ((steps + 1) * (steps + 1) <= taken.size ()) {
	steps *= 2;
    }

    for (size_t row = 0; row <= steps; row++) {
	for (size_t column = 0; column <= steps; column++) {
	    const BlendPlace place { single (x.at (static_cast<double> (column) / static_cast<double> (steps))),
				     single (y.at (static_cast<double> (row) / static_cast<double> (steps))) };

	    if (isFree (place)) {
		return place;
	    }
	}
    }

    return middle;
}
}
