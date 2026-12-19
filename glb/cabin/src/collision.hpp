#pragma once

// Prototype collision for the first-person player: ground height queries and wall push-out
// against the scene triangles. Isolated so it can later be replaced by a physics engine.
// Triangles are split into walkable (mostly upward normals) and walls (everything else).

#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace aicha::cabin {

struct Tri {
    glm::vec3 a{0.0f}, b{0.0f}, c{0.0f};
};

class CollisionWorld {
public:
    static constexpr float kWalkableMinNormalY = 0.55f;

    // Builds the XZ grid. Degenerate triangles are dropped. cell_size is in meters.
    void build(const std::vector<Tri>& tris, float cell_size = 8.0f);

    // Highest walkable surface under (x, z) with height <= max_y. Returns false if there is none.
    bool ground_at(float x, float z, float max_y, float& out_y) const;

    // Pushes a vertical capsule (XZ radius, feet at feet_y, given height) out of wall triangles.
    // Returns the corrected XZ position. Only moves in the horizontal plane.
    glm::vec2 push_out(glm::vec2 xz, float feet_y, float radius, float height) const;

    size_t triangle_count() const { return walk_.size() + walls_.size(); }
    size_t walkable_count() const { return walk_.size(); }
    size_t wall_count() const { return walls_.size(); }
    size_t grid_entries() const;
    glm::vec3 bounds_min() const { return bmin_; }
    glm::vec3 bounds_max() const { return bmax_; }

private:
    struct Face {
        glm::vec3 a, b, c, n;
        glm::vec2 amin, amax;   // XZ bounds
    };
    struct Cell {
        std::vector<uint32_t> walk;
        std::vector<uint32_t> walls;
    };

    int cell_x(float x) const;
    int cell_z(float z) const;
    const Cell* cell(int ix, int iz) const;

    std::vector<Face> walk_;
    std::vector<Face> walls_;
    std::vector<Cell> cells_;
    glm::vec2 origin_{0.0f};
    float cell_size_ = 8.0f;
    int nx_ = 0, nz_ = 0;
    glm::vec3 bmin_{0.0f}, bmax_{0.0f};
};

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection).
glm::vec3 closest_point_on_triangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);

} // namespace aicha::cabin
