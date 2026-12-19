#include "world_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>

namespace aicha::world {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTile = 4.0f;  // road and terrain tiles are 4 m square

// Small deterministic generator, so the layout is the same on every run and device.
struct Lcg {
    uint32_t state;
    float next01() {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }
};

int find_name(const std::vector<std::string>& names, const std::string& name) {
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i] == name) return static_cast<int>(i);
    return -1;
}

std::vector<int> names_with_prefix(const std::vector<std::string>& names, const std::string& prefix) {
    std::vector<int> out;
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i].compare(0, prefix.size(), prefix) == 0) out.push_back(static_cast<int>(i));
    std::sort(out.begin(), out.end(), [&](int a, int b) { return names[a] < names[b]; });
    return out;
}

} // namespace

glm::mat4 placement_matrix(const Placement& p, const ModelBox& box) {
    const glm::vec3 center = 0.5f * (box.min + box.max);
    glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p.x, 0.0f, p.z));
    m = glm::rotate(m, p.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    m = glm::scale(m, glm::vec3(p.scale));
    m = glm::translate(m, glm::vec3(-center.x, -box.min.y, -center.z));
    return m;
}

LayoutResult build_layout(const std::vector<std::string>& names, const std::vector<ModelBox>& boxes) {
    LayoutResult r;
    r.use_count.assign(names.size(), 0);
    auto place = [&](const std::string& name, float x, float z, float yaw, float scale) {
        const int idx = find_name(names, name);
        if (idx < 0) {
            r.missing.push_back(name);
            return;
        }
        r.placements.push_back(Placement{idx, x, z, yaw, scale});
        r.use_count[static_cast<size_t>(idx)]++;
    };

    const std::vector<int> roads = names_with_prefix(names, "Road_");
    const std::vector<int> nature = names_with_prefix(names, "nature_");

    // 1) Road gallery: every road piece once, on a 10 x 5 grid east of the town.
    for (size_t k = 0; k < roads.size(); ++k) {
        const float x = 30.0f + kTile * static_cast<float>(k % 10);
        const float z = -8.0f + kTile * static_cast<float>(k / 10);
        place(names[roads[k]], x, z, 0.0f, 1.0f);
    }

    // 2) Town: a cross of straight roads with a crossroad in the middle.
    place("Road_11_City_Crossroad_Crosswalks.glb", 0.0f, 0.0f, 0.0f, 1.0f);
    for (int i = -3; i <= 3; ++i) {
        if (i != 0) place("Road_01_City_Straight.glb", kTile * i, 0.0f, 0.0f, 1.0f);
    }
    for (int j = -3; j <= 3; ++j) {
        if (j != 0) place("Road_01_City_Straight.glb", 0.0f, kTile * j, kPi * 0.5f, 1.0f);
    }
    // Plaza tiles at the four corners of the cross.
    place("Road_50_Sidewalk_Plaza_Tile.glb", 8.0f, 8.0f, 0.0f, 1.0f);
    place("Road_50_Sidewalk_Plaza_Tile.glb", -8.0f, 8.0f, 0.0f, 1.0f);
    place("Road_50_Sidewalk_Plaza_Tile.glb", -8.0f, -8.0f, 0.0f, 1.0f);
    place("Road_50_Sidewalk_Plaza_Tile.glb", 8.0f, -8.0f, 0.0f, 1.0f);
    // Parked car along the x road (rotated so its length runs along x), the phone on a plaza,
    // and the character on another plaza.
    place("roadster.glb", -4.0f, 1.2f, kPi * 0.5f, 1.0f);
    place("Psx_phone_bypolygirdinteractive.glb", 8.0f, 8.0f, 0.0f, 0.5f);
    place("characterRIGGED.glb", -8.0f, 8.0f, kPi * 0.25f, 0.2f);

    // 3) Forest: a grid of terrain tiles west of the town, with every nature model scattered
    //    three times across it.
    const char* terrain[] = {"nature_terrain_flat.glb", "nature_terrain_dirt.glb",
                             "nature_terrain_hill.glb", "nature_terrain_rocky.glb"};
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 6; ++j) {
            place(terrain[(i + j) % 4], -48.0f + kTile * i, -12.0f + kTile * j, 0.0f, 1.0f);
        }
    }
    Lcg rng{0x5eed1234u};
    for (int copy = 0; copy < 3; ++copy) {
        for (int k : nature) {
            const std::string& name = names[static_cast<size_t>(k)];
            if (name.find("terrain") != std::string::npos) continue;
            const float x = -46.0f + 24.0f * rng.next01();
            const float z = -10.0f + 20.0f * rng.next01();
            const float yaw = 2.0f * kPi * rng.next01();
            const float scale = 0.9f + 0.4f * rng.next01();
            place(name, x, z, yaw, scale);
        }
    }

    // Each model must have been placed; boxes are only used to check the input is complete.
    for (size_t i = 0; i < names.size() && i < boxes.size(); ++i) {
        if (r.use_count[i] == 0) r.missing.push_back(names[i] + " (not placed)");
    }
    return r;
}

} // namespace aicha::world
