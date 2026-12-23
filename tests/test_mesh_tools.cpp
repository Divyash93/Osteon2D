// Mesh Tools: Trace settings (Detail, Concavity, Refinement, Refresh) and Generate.
#include "Test.h"
#include "Geometry.h"
#include <algorithm>
#include <cmath>
#include <utility>

using namespace osteon;

// A 96x96 image with a filled disc and a notch cut into one side.
static std::vector<uint8_t> discImage(int n) {
    std::vector<uint8_t> px((size_t)n * n * 4, 0);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float dx = x - n / 2.0f, dy = y - n / 2.0f;
            bool in = std::sqrt(dx * dx + dy * dy) < n * 0.42f;
            if (dx > 6 && std::fabs(dy) < 8) in = false; // notch
            if (in) px[((size_t)y * n + x) * 4 + 3] = 255;
        }
    return px;
}

TEST(trace_detail_controls_vertex_count) {
    auto img = discImage(96);
    TraceOptions lo, hi;
    lo.detail = 10; hi.detail = 90;
    lo.uniform = hi.uniform = 0; // Uniform adds vertices on top of the Detail budget
    auto a = traceHull(img.data(), 96, 96, lo), b = traceHull(img.data(), 96, 96, hi);
    CHECK(a.size() >= 6 && b.size() >= 6);
    CHECK(a.size() / 2 <= (size_t)traceVertexBudget(10));
    CHECK(b.size() / 2 <= (size_t)traceVertexBudget(90));
    CHECK(b.size() > a.size());
    CHECK(polygonArea(a) > 0 && polygonArea(b) > 0);
}

// No two edges of the hull cross or touch (neighbours aside).
static bool simplePolygon(const std::vector<float>& h) {
    const int n = (int)h.size() / 2;
    auto side = [&](int a, int b, int c) {
        const double v = ((double)h[b * 2] - h[a * 2]) * ((double)h[c * 2 + 1] - h[a * 2 + 1]) - ((double)h[b * 2 + 1] - h[a * 2 + 1]) * ((double)h[c * 2] - h[a * 2]);
        return v > 0 ? 1 : v < 0 ? -1 : 0;
    };
    for (int i = 0; i < n; i++)
        for (int j = i + 2; j < n; j++) {
            if (i == 0 && j == n - 1) continue;
            const int i2 = i + 1, j2 = (j + 1) % n;
            if (side(i, i2, j) * side(i, i2, j2) < 0 && side(j, j2, i) * side(j, j2, i2) < 0) return false;
        }
    return true;
}

static double distanceTo(const std::vector<float>& h, double x, double y) {
    double best = 1e18;
    for (size_t i = 0, n = h.size() / 2; i < n; i++) {
        const size_t j = (i + 1) % n;
        const double ax = h[i * 2], ay = h[i * 2 + 1], dx = h[j * 2] - ax, dy = h[j * 2 + 1] - ay, l = dx * dx + dy * dy;
        const double t = l > 0 ? std::min(1.0, std::max(0.0, ((x - ax) * dx + (y - ay) * dy) / l)) : 0;
        best = std::min(best, std::hypot(ax + dx * t - x, ay + dy * t - y));
    }
    return best;
}

// A leafy shape: a disc with many round lobes and narrow notches, as in painted foliage.
static std::vector<uint8_t> leafImage(int n) {
    std::vector<uint8_t> px((size_t)n * n * 4, 0);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const double dx = x - n / 2.0, dy = y - n / 2.0, a = std::atan2(dy, dx);
            if (std::hypot(dx, dy) < n * (0.32 + 0.09 * std::sin(a * 17) + 0.04 * std::sin(a * 5 + 1))) px[((size_t)y * n + x) * 4 + 3] = 255;
        }
    return px;
}

TEST(trace_follows_every_curve_of_the_image) {
    const int n = 600;
    const auto img = leafImage(n);
    const auto edge = joinedOutline(img.data(), n, n, 8);
    TraceOptions o; // as Trace starts out
    const auto hull = hullFromOutline(edge, o);
    CHECK(simplePolygon(hull));
    CHECK((int)hull.size() / 2 <= traceVertexBudget(o.detail) + 20);
    const float limit = traceTolerance(o.detail, (float)n * 1.42f) * 1.2f + o.padding * 3;
    double worst = 0;
    for (size_t i = 0; i + 1 < edge.size(); i += 2) worst = std::max(worst, distanceTo(hull, edge[i], edge[i + 1]));
    CHECK(worst <= limit);
    // The outline shown under the mouse is within a pixel of the art.
    const auto shown = simplifyOutline(imageOutlines(img.data(), n, n, 20)[0], 1, 3000);
    worst = 0;
    for (size_t i = 0; i + 1 < edge.size(); i += 2) worst = std::max(worst, distanceTo(shown, edge[i], edge[i + 1]));
    CHECK(worst <= 1.01);
    // At every Detail the hull is one the triangles fill exactly.
    for (float d : {0.0f, 25.0f, 50.0f, 75.0f, 100.0f})
        for (float pad : {0.0f, 1.0f, 12.0f}) {
            o.detail = d; o.padding = pad;
            const auto h = hullFromOutline(edge, o);
            CHECK(simplePolygon(h));
            const auto t = triangulateMesh(h, (int)h.size() / 2);
            double area = 0;
            for (size_t i = 0; i + 2 < t.size(); i += 3)
                area += std::fabs(polygonArea({h[t[i] * 2], h[t[i] * 2 + 1], h[t[i + 1] * 2], h[t[i + 1] * 2 + 1], h[t[i + 2] * 2], h[t[i + 2] * 2 + 1]}));
            CHECK_NEAR(area / polygonArea(h), 1, 0.001);
        }
}

TEST(trace_goes_round_every_separate_shape) {
    const int n = 200;
    std::vector<uint8_t> px((size_t)n * n * 4, 0);
    auto box = [&](int x0, int y0, int x1, int y1) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) px[((size_t)y * n + x) * 4 + 3] = 255; };
    box(20, 20, 90, 180);
    box(120, 30, 180, 80);   // two loose pieces
    box(130, 120, 170, 170);
    box(5, 5, 7, 7);         // a speck: left out
    CHECK(imageOutlines(px.data(), n, n, 8).size() == 3);
    TraceOptions o;
    const auto h = traceHull(px.data(), n, n, o);
    CHECK(simplePolygon(h));
    for (auto [x, y] : {std::pair{50.f, 100.f}, {150.f, 55.f}, {150.f, 145.f}}) CHECK(pointInPolygon(h, x, y));
    CHECK(!pointInPolygon(h, 6, 6));
    CHECK(!pointInPolygon(h, 105, 175)); // and not simply a box round everything
}

TEST(trace_uniform_subdivides_long_edges) {
    auto img = discImage(96);
    TraceOptions off, on;
    off.detail = 10; off.uniform = 0;
    on.detail = 10; on.uniform = 0.9f;
    auto a = traceHull(img.data(), 96, 96, off), b = traceHull(img.data(), 96, 96, on);
    CHECK(b.size() > a.size());
    CHECK(polygonArea(b) > 0);
}

TEST(trace_refresh_changes_result_but_stays_valid) {
    auto img = discImage(96);
    TraceOptions o;
    o.detail = 30;
    auto base = traceHull(img.data(), 96, 96, o);
    bool differs = false;
    for (int seed = 1; seed <= 6; seed++) {
        o.seed = seed;
        auto r = traceHull(img.data(), 96, 96, o);
        CHECK(r.size() >= 6);
        CHECK(polygonArea(r) > 0);
        if (r != base) differs = true;
    }
    CHECK(differs);
}

TEST(trace_concavity_and_refinement_keep_the_hull_valid) {
    auto img = discImage(96);
    for (float c : {0.0f, 50.0f, 100.0f})
        for (float r : {0.0f, 100.0f}) {
            TraceOptions o;
            o.detail = 35; o.concavity = c; o.refinement = r; o.padding = 0;
            auto h = traceHull(img.data(), 96, 96, o);
            CHECK(h.size() >= 6);
            CHECK(h.size() / 2 <= (size_t)traceVertexBudget(35));
            CHECK(polygonArea(h) > 0);
        }
    // Concavity pulls vertices into the notch: with it on, the hull has a vertex near the notch's inner corner.
    TraceOptions on, off;
    on.detail = off.detail = 30; on.concavity = 100; off.concavity = 0; on.padding = off.padding = 0;
    auto nearNotch = [&](const std::vector<float>& h) {
        int c = 0;
        for (size_t i = 0; i + 1 < h.size(); i += 2) if (h[i] > 50 && h[i] < 62 && std::fabs(h[i + 1] - 48) < 12) c++;
        return c;
    };
    CHECK(nearNotch(traceHull(img.data(), 96, 96, on)) >= nearNotch(traceHull(img.data(), 96, 96, off)));
}

TEST(generate_quad_makes_a_grid_and_repeats_add_more) {
    std::vector<float> v = {-50, -50, -50, 50, 50, 50, 50, -50};
    std::vector<int> tris = triangulateMesh(v, 4);
    std::vector<float> grid = generateVertices(v, 4, tris);
    CHECK(grid.size() / 2 >= 4);
    for (size_t i = 0; i + 1 < grid.size(); i += 2) CHECK(pointInPolygon(v, grid[i], grid[i + 1]));
    // Add them and click again: more points, all inside.
    std::vector<float> all = v;
    all.insert(all.end(), grid.begin(), grid.end());
    std::vector<int> t2 = triangulateMesh(all, 4);
    std::vector<float> more = generateVertices(all, 4, t2);
    CHECK(!more.empty());
    for (size_t i = 0; i + 1 < more.size(); i += 2) CHECK(pointInPolygon(v, more[i], more[i + 1]));
}

TEST(interpolate_uv_inside_and_outside) {
    std::vector<float> v = {0, 0, 0, 10, 10, 10, 10, 0};
    std::vector<float> uv = {0, 1, 0, 0, 1, 0, 1, 1};
    std::vector<int> tris = triangulateMesh(v, 4);
    float out[2];
    CHECK(interpolateUv(v, uv, tris, 5, 5, out));
    CHECK_NEAR(out[0], 0.5f, 1e-3);
    CHECK_NEAR(out[1], 0.5f, 1e-3);
    CHECK(!interpolateUv(v, uv, tris, 20, 5, out));
}

TEST(path_lengths_and_curve_split) {
    // Two points joined by a straight curve (handles on the line): length is the distance.
    std::vector<float> v = {-50, 0, 0, 0, 50, 0,   // in, point, out of point 0 ... handles sit on the line
                            50, 0, 100, 0, 150, 0};
    // point 0 at (0,0) with out (50,0); point 1 at (100,0) with in (50,0)
    auto len = computePathLengths(v, false);
    CHECK(len.size() == 1);
    CHECK_NEAR(len[0], 100, 0.5);
    // Splitting at the middle gives three points and two curves whose total is unchanged.
    int idx = splitPathCurve(v, false, 0, 0.5f);
    CHECK(idx == 1);
    CHECK(v.size() == 18);
    auto len2 = computePathLengths(v, false);
    CHECK(len2.size() == 2);
    CHECK_NEAR(len2[1], 100, 0.5);
    CHECK_NEAR(v[(1 * 3 + 1) * 2], 50, 0.5); // the new point sits at the middle
    // A closed path has one more curve.
    std::vector<float> tri = {-10, 0, 0, 0, 10, 0,  90, 0, 100, 0, 110, 0,  40, 80, 50, 90, 60, 100};
    CHECK(computePathLengths(tri, true).size() == 3);
    CHECK(computePathLengths(tri, false).size() == 2);
}

// Trace must never read outside the outline, whatever the shape, settings or Refresh seed (a negative index once crashed it).
TEST(trace_survives_odd_shapes_and_every_setting) {
    const int n = 80;
    for (int shape = 0; shape < 6; shape++) {
        std::vector<uint8_t> px((size_t)n * n * 4, 0);
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                float dx = x - n / 2.0f, dy = y - n / 2.0f;
                bool in = false;
                if (shape == 0) in = std::sqrt(dx * dx + dy * dy) < 30;                       // disc
                else if (shape == 1) in = std::fabs(dx) < 25 && std::fabs(dy) < 12;          // bar
                else if (shape == 2) in = (std::fabs(dx) < 8) || (std::fabs(dy) < 8);        // plus
                else if (shape == 3) in = std::fabs(dx) + std::fabs(dy) < 34;                // diamond
                else if (shape == 4) in = (x + y) % 7 < 4 && x > 10 && x < 70 && y > 10 && y < 70; // stripes (many pieces)
                else in = x > 20 && x < 24 && y > 20 && y < 60;                               // a thin line
                if (in) px[((size_t)y * n + x) * 4 + 3] = 255;
            }
        for (float detail : {0.0f, 20.0f, 60.0f, 100.0f})
            for (float conc : {0.0f, 100.0f})
                for (float refine : {0.0f, 50.0f, 100.0f})
                    for (int seed : {0, 1, 2, 5, 9}) {
                        TraceOptions o;
                        o.detail = detail; o.concavity = conc; o.refinement = refine; o.seed = seed; o.padding = (seed % 2) ? 2.0f : 0.0f;
                        std::vector<float> h = traceHull(px.data(), n, n, o);
                        CHECK(h.empty() || h.size() >= 6);
                        for (float v : h) CHECK(std::isfinite(v));
                    }
    }
}

TEST(soft_move_falls_off_smoothly) {
    std::vector<float> w = {0, 0, 5, 0, 10, 0, 20, 0};
    auto f = softMoveFactors(w, {0}, 10);
    CHECK_NEAR(f[0], 1, 1e-6);
    CHECK_NEAR(f[1], 0.5f, 1e-6);
    CHECK_NEAR(f[2], 0, 1e-6);
    CHECK_NEAR(f[3], 0, 1e-6);
    f = softMoveFactors(w, {0, 3}, 0); // no radius: only the selected ones
    CHECK(f[0] == 1 && f[1] == 0 && f[2] == 0 && f[3] == 1);
}

static double trianglesArea(const Attachment& m, const std::vector<int>& triangles) {
    double sum = 0;
    for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
        std::vector<float> tri;
        for (int e = 0; e < 3; e++) for (int x = 0; x < 2; x++) tri.push_back(m.vertices[triangles[t + e] * 2 + x]);
        const double ar = std::fabs(polygonArea(tri));
        CHECK(ar > 1e-3);
        sum += ar;
    }
    return sum;
}

TEST(grid_mesh_is_even_and_covers_the_image) {
    Attachment m;
    m.type = AttachmentType::Mesh;
    const float corners[8] = {-50, -20, -50, 20, 50, 20, 50, -20};
    const std::vector<std::pair<int, int>> sizes = {{1, 1}, {2, 2}, {8, 3}, {16, 16}};
    for (auto [c, r] : sizes) {
        gridMesh(m, corners, c, r);
        CHECK(m.vertexCount() == (c + 1) * (r + 1));
        CHECK(m.hullLength == 2 * (c + r));
        CHECK((int)m.triangles.size() == c * r * 6);
        CHECK_NEAR(trianglesArea(m, m.triangles), 4000, 0.05);
        for (int k = 0; k < m.vertexCount(); k++) { // the image is not distorted
            CHECK_NEAR(m.vertices[k * 2], -50 + 100 * m.uvs[k * 2], 1e-3);
            CHECK_NEAR(m.vertices[k * 2 + 1], 20 - 40 * m.uvs[k * 2 + 1], 1e-3);
        }
        // Create and Delete triangulate again: the edge points, all in straight lines, must survive that.
        const std::vector<int> again = triangulateMesh(m.vertices, m.hullLength);
        CHECK_NEAR(trianglesArea(m, again), 4000, 0.05);
        std::vector<int> used(m.vertexCount(), 0);
        for (int t : again) used[t] = 1;
        for (int x : used) CHECK(x);
    }
}

TEST(grid_inside_a_traced_outline_keeps_the_outline) {
    Attachment m;
    m.type = AttachmentType::Mesh;
    for (int i = 0; i < 16; i++) { // a circle in a 100 x 100 image
        const float an = i * 6.2831853f / 16, x = std::cos(an) * 50, y = std::sin(an) * 50;
        m.vertices.push_back(x); m.vertices.push_back(y);
        m.uvs.push_back(x / 100 + 0.5f); m.uvs.push_back(0.5f - y / 100);
    }
    m.hullLength = 16; m.worldVerticesLength = 32;
    const std::vector<float> hull = m.vertices;
    CHECK(gridInsideHull(m, 8, 8));
    CHECK(m.hullLength == 16);
    CHECK(std::equal(hull.begin(), hull.end(), m.vertices.begin()));
    CHECK(m.vertexCount() > 40);
    for (int k = 16; k < m.vertexCount(); k++) {
        CHECK(pointInPolygon(hull, m.vertices[k * 2], m.vertices[k * 2 + 1]));
        CHECK_NEAR(m.vertices[k * 2], (m.uvs[k * 2] - 0.5f) * 100, 1e-2);
        CHECK_NEAR(m.vertices[k * 2 + 1], (0.5f - m.uvs[k * 2 + 1]) * 100, 1e-2);
    }
    std::vector<int> used(m.vertexCount(), 0);
    for (int t : m.triangles) used[t] = 1;
    for (int x : used) CHECK(x);
    m.bones = {1, 0, 1};
    CHECK(!gridInsideHull(m, 4, 4)); // weights have to go first
}
