#pragma once

#include <array>
#include <vector>

namespace WallpaperEngine::Editor {
/**
 * Constrained Delaunay triangulation of a polygon with holes, ported from poly2tri as Wallpaper Engine carries it:
 * where the library throws, this returns false.
 *
 * Poly2Tri Copyright (c) 2009-2018, Poly2Tri Contributors, https://github.com/jhasse/poly2tri, BSD 3-Clause:
 * redistribution and use in source and binary forms, with or without modification, are permitted provided that this
 * notice, the conditions and the disclaimer are retained; the names of the contributors may not be used to endorse
 * derived products. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
 * IMPLIED WARRANTIES ARE DISCLAIMED. IN NO EVENT SHALL THEY BE LIABLE FOR ANY DAMAGES ARISING FROM ITS USE.
 *
 * `ringEnds` holds the end of every ring in `points`, the outer one first. The triangles index `points`.
 */
bool sweepTriangulation (
    const std::vector<std::array<double, 2>>& points, const std::vector<int>& ringEnds,
    std::vector<std::array<int, 3>>& triangles
);
}
