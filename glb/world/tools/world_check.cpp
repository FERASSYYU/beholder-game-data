// Host check for the prototype world (no GL): loads every model in a directory with the GLB
// reader, computes bounds, builds the layout and reports coverage. Exit code 1 on any failure.
// Usage: world_check <models_dir>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "aicha/glb/glb_loader.hpp"
#include "world_layout.hpp"
#include "world_model.hpp"
#include "world_models.inc"

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: world_check <models_dir>\n"); return 2; }
    const std::string dir = argv[1];
    const size_t count = sizeof(kWorldModelNames) / sizeof(kWorldModelNames[0]);
    aicha::glb::GlbAssetLoader loader;
    std::vector<std::string> names;
    std::vector<aicha::world::ModelBox> boxes;
    std::vector<std::string> failed;
    size_t prims = 0, tris = 0;

    for (size_t i = 0; i < count; ++i) {
        const std::string name = kWorldModelNames[i];
        const std::string path = dir + "/" + name;
        auto r = loader.load_from_file(path);
        names.push_back(name);
        if (!r.ok()) {
            failed.push_back(name + " :: " + r.error.format());
            boxes.push_back(aicha::world::ModelBox{});
            continue;
        }
        boxes.push_back(aicha::world::compute_model_box(r.asset));
        for (const auto& fp : aicha::world::flatten_model(r.asset)) {
            prims++;
            tris += (fp.prim->indices_u32.empty() ? fp.prim->vertices.size() : fp.prim->indices_u32.size()) / 3;
        }
    }

    const aicha::world::LayoutResult layout = aicha::world::build_layout(names, boxes);
    size_t not_placed = 0;
    for (size_t i = 0; i < layout.use_count.size(); ++i) if (layout.use_count[i] == 0) not_placed++;

    std::printf("models=%zu failed=%zu placements=%zu not_placed=%zu layout_missing=%zu prims=%zu tris=%zu\n",
                count, failed.size(), layout.placements.size(), not_placed, layout.missing.size(), prims, tris);
    for (const std::string& f : failed) std::printf("FAILED %s\n", f.c_str());
    for (const std::string& m : layout.missing) std::printf("MISSING %s\n", m.c_str());
    return (failed.empty() && not_placed == 0 && layout.missing.empty()) ? 0 : 1;
}
