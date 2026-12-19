#include "collision.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace aicha::cabin {

namespace {

constexpr int kMaxCellsPerAxis = 256;

bool point_in_xz_triangle(glm::vec2 p, glm::vec3 a, glm::vec3 b, glm::vec3 c, float& y_out) {
    const glm::vec2 a2(a.x, a.z), b2(b.x, b.z), c2(c.x, c.z);
    const glm::vec2 v0 = b2 - a2, v1 = c2 - a2, v2 = p - a2;
    const float den = v0.x * v1.y - v1.x * v0.y;
    if (std::fabs(den) < 1e-8f) return false;
    const float u = (v2.x * v1.y - v1.x * v2.y) / den;
    const float v = (v0.x * v2.y - v2.x * v0.y) / den;
    const float eps = -1e-4f;
    if (u < eps || v < eps || u + v > 1.0f - eps) return false;
    y_out = a.y + u * (b.y - a.y) + v * (c.y - a.y);
    return true;
}

} // namespace

glm::vec3 closest_point_on_triangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    const glm::vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const glm::vec3 bp = p - b;
    const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    const glm::vec3 cp = p - c;
    const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return b + (c - b) * w;
    }
    const float denom = 1.0f / (va + vb + vc);
    const float v = vb * denom, w = vc * denom;
    return a + ab * v + ac * w;
}

void CollisionWorld::build(const std::vector<Tri>& tris, float cell_size) {
    walk_.clear();
    walls_.clear();
    cells_.clear();
    const float inf = std::numeric_limits<float>::max();
    bmin_ = glm::vec3(inf);
    bmax_ = glm::vec3(-inf);

    for (const Tri& t : tris) {
        const glm::vec3 n = glm::cross(t.b - t.a, t.c - t.a);
        const float len = glm::length(n);
        if (!(len > 1e-9f) || !std::isfinite(len)) continue;   // degenerate or NaN
        Face f;
        f.a = t.a; f.b = t.b; f.c = t.c;
        f.n = n / len;
        if (f.n.y < 0.0f) f.n = -f.n;   // store upward-facing normal for slope test
        f.amin = glm::min(glm::vec2(t.a.x, t.a.z), glm::min(glm::vec2(t.b.x, t.b.z), glm::vec2(t.c.x, t.c.z)));
        f.amax = glm::max(glm::vec2(t.a.x, t.a.z), glm::max(glm::vec2(t.b.x, t.b.z), glm::vec2(t.c.x, t.c.z)));
        bmin_ = glm::min(bmin_, glm::min(t.a, glm::min(t.b, t.c)));
        bmax_ = glm::max(bmax_, glm::max(t.a, glm::max(t.b, t.c)));
        if (f.n.y >= kWalkableMinNormalY) walk_.push_back(f);
        else walls_.push_back(f);
    }
    if (walk_.empty() && walls_.empty()) {
        bmin_ = bmax_ = glm::vec3(0.0f);
        return;
    }

    // Grid over XZ. Cell size grows if the scene would need too many cells.
    float cs = std::max(cell_size, 0.5f);
    cell_size_ = cs;
    origin_ = glm::vec2(bmin_.x, bmin_.z);
    nx_ = std::max(1, static_cast<int>(std::ceil((bmax_.x - bmin_.x) / cs)) + 1);
    nz_ = std::max(1, static_cast<int>(std::ceil((bmax_.z - bmin_.z) / cs)) + 1);
    cells_.assign(static_cast<size_t>(nx_) * nz_, Cell{});

    auto insert = [&](std::vector<Face>& faces, bool walkable) {
        for (uint32_t i = 0; i < faces.size(); ++i) {
            const Face& f = faces[i];
            const int x0 = cell_x(f.amin.x), x1 = cell_x(f.amax.x);
            const int z0 = cell_z(f.amin.y), z1 = cell_z(f.amax.y);
            for (int iz = z0; iz <= z1; ++iz)
                for (int ix = x0; ix <= x1; ++ix) {
                    Cell& c = cells_[static_cast<size_t>(iz) * nx_ + ix];
                    (walkable ? c.walk : c.walls).push_back(i);
                }
        }
    };
    insert(walk_, true);
    insert(walls_, false);
}

int CollisionWorld::cell_x(float x) const {
    return std::clamp(static_cast<int>(std::floor((x - origin_.x) / cell_size_)), 0, nx_ - 1);
}

int CollisionWorld::cell_z(float z) const {
    return std::clamp(static_cast<int>(std::floor((z - origin_.y) / cell_size_)), 0, nz_ - 1);
}

const CollisionWorld::Cell* CollisionWorld::cell(int ix, int iz) const {
    if (ix < 0 || iz < 0 || ix >= nx_ || iz >= nz_) return nullptr;
    return &cells_[static_cast<size_t>(iz) * nx_ + ix];
}

bool CollisionWorld::ground_at(float x, float z, float max_y, float& out_y) const {
    if (cells_.empty() || !std::isfinite(x) || !std::isfinite(z)) return false;
    const Cell* c = cell(cell_x(x), cell_z(z));
    if (!c) return false;
    bool found = false;
    float best = -std::numeric_limits<float>::max();
    for (uint32_t i : c->walk) {
        const Face& f = walk_[i];
        if (x < f.amin.x - 1e-4f || x > f.amax.x + 1e-4f || z < f.amin.y - 1e-4f || z > f.amax.y + 1e-4f) continue;
        float y = 0.0f;
        if (point_in_xz_triangle(glm::vec2(x, z), f.a, f.b, f.c, y) && y <= max_y && y > best) {
            best = y;
            found = true;
        }
    }
    if (found) out_y = best;
    return found;
}

glm::vec2 CollisionWorld::push_out(glm::vec2 xz, float feet_y, float radius, float height) const {
    if (cells_.empty() || !std::isfinite(xz.x) || !std::isfinite(xz.y)) return xz;
    const float sample_ys[3] = {feet_y + 0.35f, feet_y + height * 0.5f, feet_y + height - 0.3f};
    for (int iter = 0; iter < 3; ++iter) {
        bool moved = false;
        const int x0 = cell_x(xz.x - radius), x1 = cell_x(xz.x + radius);
        const int z0 = cell_z(xz.y - radius), z1 = cell_z(xz.y + radius);
        for (int iz = z0; iz <= z1; ++iz)
            for (int ix = x0; ix <= x1; ++ix) {
                const Cell* c = cell(ix, iz);
                if (!c) continue;
                for (uint32_t fi : c->walls) {
                    const Face& f = walls_[fi];
                    if (xz.x + radius < f.amin.x || xz.x - radius > f.amax.x ||
                        xz.y + radius < f.amin.y || xz.y - radius > f.amax.y) continue;
                    for (float sy : sample_ys) {
                        const glm::vec3 center(xz.x, sy, xz.y);
                        const glm::vec3 q = closest_point_on_triangle(center, f.a, f.b, f.c);
                        const glm::vec3 d = center - q;
                        const float dist = glm::length(d);
                        if (dist >= radius || dist < 1e-6f) continue;
                        // Push out horizontally along the direction from the surface point.
                        glm::vec2 dir(d.x, d.z);
                        const float dl = glm::length(dir);
                        if (dl < 1e-6f) continue;
                        xz += dir / dl * (radius - dist);
                        moved = true;
                    }
                }
            }
        if (!moved) break;
    }
    return xz;
}

size_t CollisionWorld::grid_entries() const {
    size_t n = 0;
    for (const Cell& c : cells_) n += c.walk.size() + c.walls.size();
    return n;
}

} // namespace aicha::cabin
