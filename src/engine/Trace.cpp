// Outline tracing: the exact edge of an image's shapes, and the hull a mesh gets from it (Mesh Tools > Trace).
#include "Geometry.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <queue>

namespace osteon {

namespace {

struct P2 { double x, y; };

double pointSegmentDist(P2 p, P2 a, P2 b) {
    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
    t = std::clamp(t, 0.0, 1.0);
    const double ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
    return std::sqrt(ex * ex + ey * ey);
}

double orient(P2 a, P2 b, P2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

std::vector<P2> toPoints(const std::vector<float>& v) {
    std::vector<P2> p(v.size() / 2);
    for (size_t i = 0; i < p.size(); i++) p[i] = {v[i * 2], v[i * 2 + 1]};
    return p;
}

/** One byte per pixel (1 = part of the shape) with an empty border, so looking one pixel outside the image is safe. */
struct Mask {
    int w, h;
    std::vector<uint8_t> px;
    Mask(int width, int height) : w(width), h(height), px((size_t)(width + 2) * (height + 2), 0) {}
    uint8_t* row(int y) { return &px[(size_t)(y + 1) * (w + 2) + 1]; }
    bool at(int x, int y) const { return px[(size_t)(y + 1) * (w + 2) + 1 + x] != 0; }
};

/** Walks round the shape whose first pixel (in reading order) is x0, y0, with the shape on the right. Corners only. */
std::vector<P2> walkEdge(const Mask& m, int x0, int y0) {
    static const int DX[4] = {1, 0, -1, 0}, DY[4] = {0, 1, 0, -1};
    // The pixels ahead on the left and on the right of a corner, for each direction.
    static const int LX[4] = {0, 0, -1, -1}, LY[4] = {-1, 0, 0, -1}, RX[4] = {0, -1, -1, 0}, RY[4] = {0, 0, -1, -1};
    std::vector<P2> loop;
    int cx = x0, cy = y0, dir = 0;
    loop.push_back({(double)cx, (double)cy});
    size_t guard = m.px.size() * 4;
    do {
        cx += DX[dir]; cy += DY[dir];
        if (cx == x0 && cy == y0) break;
        const bool left = m.at(cx + LX[dir], cy + LY[dir]), right = m.at(cx + RX[dir], cy + RY[dir]);
        if (!left && right) continue; // straight on
        const int nd = left ? (dir + 3) % 4 : (dir + 1) % 4;
        P2 p{(double)cx, (double)cy};
        if (left && !right) { // two pixels touch at this corner only: the edge comes by twice, so keep the two passes apart
            const int a = (dir + 3) % 4, b = (nd + 3) % 4;
            p.x += 0.25 * (DX[a] + DX[b]); p.y += 0.25 * (DY[a] + DY[b]);
        }
        loop.push_back(p);
        dir = nd;
    } while (--guard);
    return loop;
}

struct Piece { int x, y; long long area; };

/** The separate shapes in the image (pixels touching at a corner belong together), largest first, drawn into `mask`. */
std::vector<Piece> findPieces(const uint8_t* rgba, int w, int h, int alphaThreshold, double minShare, size_t maxPieces, Mask& mask) {
    struct Run { int y, x0, x1; };
    std::vector<Run> runs;
    std::vector<int> parent;
    auto find = [&](int i) { while (parent[i] != i) i = parent[i] = parent[parent[i]]; return i; };
    size_t prevBegin = 0, prevEnd = 0;
    for (int y = 0; y < h; y++) {
        const uint8_t* a = rgba + (size_t)y * w * 4 + 3;
        const size_t begin = runs.size();
        size_t p = prevBegin;
        for (int x = 0; x < w;) {
            if (a[(size_t)x * 4] <= alphaThreshold) { x++; continue; }
            const int x0 = x;
            while (x < w && a[(size_t)x * 4] > alphaThreshold) x++;
            const int id = (int)runs.size();
            runs.push_back({y, x0, x});
            parent.push_back(id);
            while (p < prevEnd && runs[p].x1 < x0) p++;
            for (size_t q = p; q < prevEnd && runs[q].x0 <= x; q++) {
                const int r1 = find((int)q), r2 = find(id);
                if (r1 != r2) parent[std::max(r1, r2)] = std::min(r1, r2); // the root is the first run in reading order
            }
        }
        prevBegin = begin; prevEnd = runs.size();
    }
    std::vector<long long> area(runs.size(), 0);
    for (size_t i = 0; i < runs.size(); i++) area[find((int)i)] += runs[i].x1 - runs[i].x0;
    std::vector<int> roots;
    for (size_t i = 0; i < runs.size(); i++) if (parent[i] == (int)i) roots.push_back((int)i);
    std::stable_sort(roots.begin(), roots.end(), [&](int l, int r) { return area[l] > area[r]; });
    std::vector<char> kept(runs.size(), 0);
    std::vector<Piece> pieces;
    for (int r : roots) {
        // Specks (a stray brush dot) are left out; the largest shape always counts.
        if (!pieces.empty() && (pieces.size() >= maxPieces || area[r] < 16 || (double)area[r] < minShare * (double)pieces[0].area)) break;
        kept[r] = 1;
        pieces.push_back({runs[r].x0, runs[r].y, area[r]});
    }
    for (size_t i = 0; i < runs.size(); i++)
        if (kept[find((int)i)]) std::memset(mask.row(runs[i].y) + runs[i].x0, 1, (size_t)(runs[i].x1 - runs[i].x0));
    return pieces;
}

/** Joins the pieces with thin bridges where they are closest, so that one hull can go round all of them. */
void bridgePieces(Mask& mask, const std::vector<std::vector<P2>>& loops) {
    struct Node { P2 p; int piece; double best; P2 from; };
    size_t total = 0;
    for (auto& l : loops) total += l.size();
    const size_t step = std::max<size_t>(1, total / 3000);
    std::vector<std::vector<Node>> nodes(loops.size());
    for (size_t i = 0; i < loops.size(); i++)
        for (size_t k = 0; k < loops[i].size(); k += step) nodes[i].push_back({loops[i][k], (int)i, 1e300, {0, 0}});
    std::vector<char> joined(loops.size(), 0);
    size_t added = 0;
    joined[0] = 1;
    for (size_t round = 1; round < loops.size(); round++) {
        double best = 1e300;
        size_t next = 0;
        P2 a{0, 0}, b{0, 0};
        for (size_t i = 0; i < loops.size(); i++) {
            if (joined[i]) continue;
            for (Node& n : nodes[i]) {
                for (const Node& s : nodes[added]) {
                    const double dx = n.p.x - s.p.x, dy = n.p.y - s.p.y, d = dx * dx + dy * dy;
                    if (d < n.best) { n.best = d; n.from = s.p; }
                }
                if (n.best < best) { best = n.best; next = i; a = n.from; b = n.p; }
            }
        }
        const int steps = std::max(1, (int)std::ceil(std::sqrt(best) * 2));
        for (int s = 0; s <= steps; s++) {
            const int x = (int)std::floor(a.x + (b.x - a.x) * s / steps), y = (int)std::floor(a.y + (b.y - a.y) * s / steps);
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++)
                    if (x + ox >= 0 && y + oy >= 0 && x + ox < mask.w && y + oy < mask.h) mask.row(y + oy)[x + ox] = 1;
        }
        joined[next] = 1;
        added = next;
    }
}

std::vector<float> flat(const std::vector<P2>& p) {
    std::vector<float> out;
    out.reserve(p.size() * 2);
    for (P2 q : p) { out.push_back((float)q.x); out.push_back((float)q.y); }
    return out;
}

/** Keeps the points between first and last (unwrapped indices) that stand out by more than eps. `mult` (optional)
 *  scales each point's distance, so points in concave pockets win a vertex sooner. */
void douglasPeucker(const std::vector<P2>& p, int first, int last, double eps, std::vector<char>& keep, const std::vector<double>* mult) {
    std::vector<std::pair<int, int>> stack{{first, last}};
    const int n = (int)p.size();
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        double maxD = -1; int idx = -1;
        const P2 pa = p[a % n], pb = p[b % n];
        for (int i = a + 1; i < b; i++) {
            const int k = i >= n ? i - n : i;
            double d = pointSegmentDist(p[k], pa, pb);
            if (mult) d *= (*mult)[k];
            if (d > maxD) { maxD = d; idx = i; }
        }
        if (idx >= 0 && maxD > eps) {
            keep[idx % n] = 1;
            stack.push_back({a, idx});
            stack.push_back({idx, b});
        }
    }
}

/** Indices (ascending) of the loop points that describe the shape: the one that stands out most is added first, until
 *  the rest is within eps or maxPoints are used. `anchor` is always kept. eps becomes the tolerance reached. */
std::vector<int> simplifyTo(const std::vector<P2>& p, double& eps, int maxPoints, int anchor, const std::vector<double>* mult) {
    const int n = (int)p.size();
    std::vector<int> out;
    if (n <= 3) { out.resize(n); std::iota(out.begin(), out.end(), 0); return out; }
    int far = anchor; double farD = -1;
    for (int i = 0; i < n; i++) {
        const double dx = p[i].x - p[anchor].x, dy = p[i].y - p[anchor].y, d = dx * dx + dy * dy;
        if (d > farD) { farD = d; far = i; }
    }
    struct Stretch { double d; int a, b, at; bool operator<(const Stretch& o) const { return d < o.d; } };
    std::priority_queue<Stretch> open; // the stretches of outline not yet described, the worst on top
    auto add = [&](int a, int b) { // unwrapped indices
        Stretch s{-1, a, b, -1};
        for (int i = a + 1; i < b; i++) {
            const int k = i >= n ? i - n : i;
            const double d = pointSegmentDist(p[k], p[a % n], p[b % n]) * (mult ? (*mult)[k] : 1.0);
            if (d > s.d) { s.d = d; s.at = i; }
        }
        if (s.at >= 0) open.push(s);
    };
    const int a = std::min(anchor, far), b = std::max(anchor, far);
    out = {a, b};
    add(a, b);
    add(b, a + n);
    // A shape thinner than eps would end as a line: it gets its corners whatever the tolerance.
    while (!open.empty() && (int)out.size() < maxPoints && (open.top().d > eps || out.size() < 4)) {
        const Stretch s = open.top();
        if (s.d <= 0) break;
        open.pop();
        out.push_back(s.at % n);
        add(s.a, s.at);
        add(s.at, s.b);
    }
    if (!open.empty()) eps = std::max(eps, open.top().d);
    std::sort(out.begin(), out.end());
    return out;
}

/** Calls hit(i, j) for every two edges (i -> i+1, j -> j+1) of the closed polygon that cross or touch. */
template <class F> void crossings(const std::vector<P2>& p, F hit) {
    const int n = (int)p.size();
    // Edges sorted by their left end: only edges that overlap in x are compared.
    struct Edge { double x0, x1, y0, y1; int i; };
    std::vector<Edge> e(n);
    for (int i = 0; i < n; i++) {
        const P2 a = p[i], b = p[(i + 1) % n];
        e[i] = {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y), i};
    }
    std::sort(e.begin(), e.end(), [](const Edge& l, const Edge& r) { return l.x0 < r.x0; });
    for (int s = 0; s < n; s++)
        for (int t = s + 1; t < n && e[t].x0 <= e[s].x1; t++) {
            if (e[t].y0 > e[s].y1 || e[t].y1 < e[s].y0) continue;
            const int i = e[s].i, j = e[t].i;
            const P2 a = p[i], b = p[(i + 1) % n], c = p[j], d = p[(j + 1) % n];
            if ((i + 1) % n == j || (j + 1) % n == i) { // neighbours share a point: only folding back onto each other counts
                const P2 mid = (i + 1) % n == j ? b : a, one = (i + 1) % n == j ? a : b, two = (i + 1) % n == j ? d : c;
                if (n > 3 && orient(one, mid, two) == 0 && (one.x - mid.x) * (two.x - mid.x) + (one.y - mid.y) * (two.y - mid.y) > 0) hit(i, j);
                continue;
            }
            if (orient(a, b, c) * orient(a, b, d) <= 0 && orient(c, d, a) * orient(c, d, b) <= 0) hit(i, j);
        }
}

std::vector<P2> pick(const std::vector<P2>& p, const std::vector<int>& idx) {
    std::vector<P2> out;
    out.reserve(idx.size());
    for (int i : idx) out.push_back(p[i]);
    return out;
}

/** Leaving points out can make the hull cross itself in tight spots: put points back there until it does not. */
void uncross(const std::vector<P2>& loop, std::vector<int>& idx) {
    const int n = (int)loop.size();
    for (int round = 0; round < 64; round++) {
        const int m = (int)idx.size();
        std::vector<char> split(m, 0);
        bool any = false;
        crossings(pick(loop, idx), [&](int i, int j) { split[i] = split[j] = 1; any = true; });
        if (!any) return;
        std::vector<int> more;
        for (int k = 0; k < m; k++) {
            if (!split[k]) continue;
            const int from = idx[k], to = k + 1 < m ? idx[k + 1] : idx[0] + n;
            double best = -1; int at = -1;
            for (int i = from + 1; i < to; i++) {
                const double d = pointSegmentDist(loop[i % n], loop[from], loop[to % n]);
                if (d > best) { best = d; at = i % n; }
            }
            if (at >= 0) more.push_back(at);
        }
        if (more.empty()) return;
        idx.insert(idx.end(), more.begin(), more.end());
        std::sort(idx.begin(), idx.end());
        idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    }
}

/** Moves the hull outwards by `padding` pixels (never so far in a tight spot that it would cross itself). */
std::vector<float> finishHull(const std::vector<P2>& simple, double padding) {
    const int n = (int)simple.size();
    std::vector<P2> dir(n, {0, 0}), out = simple;
    if (padding != 0) {
        for (int i = 0; i < n; i++) {
            const P2 a = simple[(i + n - 1) % n], b = simple[i], c = simple[(i + 1) % n];
            // The shape is on the right of the walk: the outward normal of an edge (dx, dy) is (dy, -dx).
            const double l1 = std::max(1e-9, std::hypot(b.x - a.x, b.y - a.y)), l2 = std::max(1e-9, std::hypot(c.x - b.x, c.y - b.y));
            const double n1x = (b.y - a.y) / l1, n1y = -(b.x - a.x) / l1, n2x = (c.y - b.y) / l2, n2y = -(c.x - b.x) / l2;
            double bx = n1x + n2x, by = n1y + n2y, bl = std::hypot(bx, by);
            if (bl < 1e-9) { bx = n1x; by = n1y; bl = 1; }
            bx /= bl; by /= bl;
            const double s = padding / std::max(0.35, bx * n1x + by * n1y); // limit spikes on sharp corners
            dir[i] = {bx * s, by * s};
        }
        std::vector<double> amount(n, 1.0);
        // Where the moved edges cross, their points go back: first part of the way, then all of it. The hull did not cross
        // itself before, so this always ends.
        for (int round = 0;; round++) {
            for (int i = 0; i < n; i++) // as the floats the mesh stores, so rounding cannot bring a crossing back
                out[i] = {(float)(simple[i].x + dir[i].x * amount[i]), (float)(simple[i].y + dir[i].y * amount[i])};
            bool any = false;
            std::vector<char> less(n, 0);
            crossings(out, [&](int i, int j) { less[i] = less[(i + 1) % n] = less[j] = less[(j + 1) % n] = 1; any = true; });
            if (!any) break;
            bool changed = false;
            for (int i = 0; i < n; i++)
                if (less[i] && amount[i] > 0) { amount[i] = round >= 3 ? 0 : amount[i] * 0.4; changed = true; }
            if (!changed) break;
        }
    }
    std::vector<float> result = flat(out);
    if (polygonArea(result) < 0) { // keep a consistent winding
        std::reverse(out.begin(), out.end());
        result = flat(out);
    }
    return result;
}

/** Convex hull (monotone chain) of loop points. */
std::vector<P2> convexHullOf(std::vector<P2> pts) {
    std::sort(pts.begin(), pts.end(), [](P2 a, P2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    pts.erase(std::unique(pts.begin(), pts.end(), [](P2 a, P2 b) { return a.x == b.x && a.y == b.y; }), pts.end());
    if (pts.size() < 3) return pts;
    std::vector<P2> h(pts.size() * 2);
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); i++) { while (k >= 2 && orient(h[k - 2], h[k - 1], pts[i]) <= 0) k--; h[k++] = pts[i]; }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; i--) { while (k >= t && orient(h[k - 2], h[k - 1], pts[i - 1]) <= 0) k--; h[k++] = pts[i - 1]; }
    h.resize(k - 1);
    return h;
}

/** The size of the traced shape: the diagonal of its bounds. */
double shapeSize(const std::vector<P2>& p) {
    double minX = 1e30, maxX = -1e30, minY = 1e30, maxY = -1e30;
    for (P2 q : p) { minX = std::min(minX, q.x); maxX = std::max(maxX, q.x); minY = std::min(minY, q.y); maxY = std::max(maxY, q.y); }
    return std::hypot(maxX - minX, maxY - minY);
}

/** Slides each vertex along the outline to where its two edges hug the pixels best. */
void refine(const std::vector<P2>& loop, std::vector<int>& idx, int passes) {
    const int n = (int)loop.size();
    if (idx.size() < 4 || passes <= 0) return;
    // Running sums over the outline (three times round, so indices can run past either end): the squared distances of
    // any stretch of it to a line come from them at once instead of point by point.
    struct Sum { double x = 0, y = 0, xx = 0, xy = 0, yy = 0; };
    std::vector<Sum> sum((size_t)n * 3 + 1);
    P2 mid{0, 0};
    for (P2 q : loop) { mid.x += q.x / n; mid.y += q.y / n; }
    for (int i = 0; i < n * 3; i++) {
        const double x = loop[i % n].x - mid.x, y = loop[i % n].y - mid.y;
        const Sum& s = sum[i];
        sum[i + 1] = {s.x + x, s.y + y, s.xx + x * x, s.xy + x * y, s.yy + y * y};
    }
    auto cost = [&](int from, int to) { // the points strictly between from and to against the line through both
        const int count = to - from - 1;
        if (count <= 0) return 0.0;
        const Sum &s0 = sum[from + n + 1], &s1 = sum[to + n];
        const P2 a = loop[(from + n) % n], b = loop[(to + n) % n];
        const double ax = a.x - mid.x, ay = a.y - mid.y, len = std::hypot(b.x - a.x, b.y - a.y);
        const double sx = s1.x - s0.x, sy = s1.y - s0.y;
        const double xx = s1.xx - s0.xx - 2 * ax * sx + count * ax * ax, yy = s1.yy - s0.yy - 2 * ay * sy + count * ay * ay;
        const double xy = s1.xy - s0.xy - ax * sy - ay * sx + count * ax * ay;
        if (len < 1e-9) return xx + yy;
        const double nx = -(b.y - a.y) / len, ny = (b.x - a.x) / len;
        return std::max(0.0, nx * nx * xx + 2 * nx * ny * xy + ny * ny * yy);
    };
    for (int pass = 0; pass < passes && idx.size() >= 4; pass++) {
        const int m = (int)idx.size();
        bool moved = false;
        for (int k = 0; k < m; k++) {
            int prev = idx[(k + m - 1) % m], next = idx[(k + 1) % m];
            const int cur = idx[k];
            if (prev > cur) prev -= n; // unwrapped, so prev < cur < next
            if (next < cur) next += n;
            int bestJ = cur;
            double bestC = cost(prev, cur) + cost(cur, next);
            for (int j = prev + 1; j < next; j++) {
                const double c = cost(prev, j) + cost(j, next);
                if (c < bestC - 1e-6) { bestC = c; bestJ = j; }
            }
            if (bestJ != cur) { idx[k] = ((bestJ % n) + n) % n; moved = true; }
        }
        std::sort(idx.begin(), idx.end());
        idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
        if (!moved) break;
    }
}

} // namespace

std::vector<std::vector<float>> imageOutlines(const uint8_t* rgba, int w, int h, int alphaThreshold) {
    std::vector<std::vector<float>> out;
    if (!rgba || w <= 0 || h <= 0) return out;
    Mask mask(w, h);
    for (const Piece& p : findPieces(rgba, w, h, alphaThreshold, 0.0001, 256, mask)) out.push_back(flat(walkEdge(mask, p.x, p.y)));
    return out;
}

std::vector<float> joinedOutline(const uint8_t* rgba, int w, int h, int alphaThreshold) {
    if (!rgba || w <= 0 || h <= 0) return {};
    Mask mask(w, h);
    const std::vector<Piece> pieces = findPieces(rgba, w, h, alphaThreshold, 0.0002, 64, mask);
    if (pieces.empty()) return {};
    std::vector<std::vector<P2>> loops;
    for (const Piece& p : pieces) loops.push_back(walkEdge(mask, p.x, p.y));
    if (loops.size() == 1) return flat(loops[0]);
    bridgePieces(mask, loops);
    for (int y = 0; y < h; y++)
        if (const void* first = std::memchr(mask.row(y), 1, (size_t)w)) return flat(walkEdge(mask, (int)((const uint8_t*)first - mask.row(y)), y));
    return {};
}

std::vector<float> simplifyOutline(const std::vector<float>& outline, float tolerance, int maxPoints) {
    const std::vector<P2> loop = toPoints(outline);
    double eps = std::max(0.01f, tolerance);
    return flat(pick(loop, simplifyTo(loop, eps, std::max(3, maxPoints), 0, nullptr)));
}

std::vector<float> traceHull(const uint8_t* rgba, int w, int h, int alphaThreshold, int maxVertices, float padding) {
    const std::vector<std::vector<float>> pieces = imageOutlines(rgba, w, h, alphaThreshold);
    if (pieces.empty()) return {};
    return finishHull(toPoints(simplifyOutline(pieces[0], 1.0f, maxVertices)), padding);
}

int traceVertexBudget(float detail) {
    const float t = std::clamp(detail / 100.0f, 0.0f, 1.0f);
    return 8 + (int)std::lround(t * t * 1192);
}

float traceTolerance(float detail, float size) {
    const float t = std::clamp(detail / 100.0f, 0.0f, 1.0f);
    return std::max(0.75f, size * 0.03f * std::pow(0.0125f, t));
}

std::vector<float> traceHull(const uint8_t* rgba, int w, int h, const TraceOptions& o) {
    return hullFromOutline(joinedOutline(rgba, w, h, o.alphaThreshold), o);
}

std::vector<float> hullFromOutline(const std::vector<float>& outline, const TraceOptions& o) {
    const std::vector<P2> loop = toPoints(outline);
    const int n = (int)loop.size();
    if (n < 3) return {};
    const double size = shapeSize(loop);
    const int budget = traceVertexBudget(o.detail);
    // The seed (Refresh) moves where the outline is cut and nudges the tolerance, so each refresh differs a little.
    const int anchor = o.seed ? (int)(((unsigned)o.seed * 2654435761u) % (unsigned)n) : 0;
    double eps = traceTolerance(o.detail, (float)size) * (o.seed ? 1.0 + 0.12 * (double)(((unsigned)o.seed * 40503u) % 1000u) / 1000.0 : 1.0);
    // Concavity: points deep inside a pocket of the outline (far from its convex hull) count for more, but never so
    // much that the steps between single pixels do.
    std::vector<double> mult;
    if (o.concavity > 0 && n > 3) {
        const std::vector<P2> ch = convexHullOf(loop);
        const int m = (int)ch.size();
        const double most = std::min(1.0 + std::min(100.0f, o.concavity) / 100.0 * 2.0, std::max(1.0, eps / 0.75));
        if (m >= 3 && most > 1) {
            mult.assign(n, 1.0);
            std::vector<double> nx(m), ny(m), c(m); // the hull is convex: the distance to its edges' lines is enough
            for (int k = 0; k < m; k++) {
                const P2 a = ch[k], b = ch[(k + 1) % m];
                const double len = std::max(1e-9, std::hypot(b.x - a.x, b.y - a.y));
                nx[k] = -(b.y - a.y) / len; ny[k] = (b.x - a.x) / len; c[k] = -(nx[k] * a.x + ny[k] * a.y);
            }
            for (int i = 0; i < n; i++) {
                double best = 1e18;
                for (int k = 0; k < m; k++) best = std::min(best, std::fabs(nx[k] * loop[i].x + ny[k] * loop[i].y + c[k]));
                mult[i] = 1.0 + (most - 1.0) * std::min(1.0, best / (0.08 * size));
            }
        }
    }
    const std::vector<double>* mp = mult.empty() ? nullptr : &mult;
    std::vector<int> idx = simplifyTo(loop, eps, budget, anchor, mp);
    // Refinement: slide the vertices, then add one wherever that left the outline further away than Detail allows.
    refine(loop, idx, (int)std::lround(std::clamp(o.refinement, 0.0f, 100.0f) / 100.0f * 6));
    if (idx.size() >= 3 && (int)idx.size() < budget) {
        std::vector<char> keep(n, 0);
        for (int i : idx) keep[i] = 1;
        for (size_t k = 0; k < idx.size(); k++) douglasPeucker(loop, idx[k], k + 1 < idx.size() ? idx[k + 1] : idx[0] + n, eps, keep, mp);
        std::vector<int> more;
        for (int i = 0; i < n; i++) if (keep[i]) more.push_back(i);
        if ((int)more.size() <= budget) idx = std::move(more);
    }
    uncross(loop, idx);
    std::vector<P2> pts = pick(loop, idx);
    // Uniform: subdivide edges longer than a limit that shrinks as the slider rises (0 leaves the hull alone).
    if (o.uniform > 0 && pts.size() >= 3) {
        const double limit = std::max(size * 0.04, size * 0.5 * (1.0 - std::min(1.0f, o.uniform)));
        std::vector<P2> out;
        for (size_t i = 0; i < pts.size(); i++) {
            const P2 a = pts[i], b = pts[(i + 1) % pts.size()];
            out.push_back(a);
            const int parts = (int)std::ceil(std::hypot(b.x - a.x, b.y - a.y) / limit);
            for (int k = 1; k < parts; k++) out.push_back({a.x + (b.x - a.x) * k / parts, a.y + (b.y - a.y) * k / parts});
        }
        pts = std::move(out);
    }
    return finishHull(pts, o.padding);
}

} // namespace osteon
