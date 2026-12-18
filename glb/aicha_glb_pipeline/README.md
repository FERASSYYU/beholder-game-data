# AICHA GLB ASSET PIPELINE 0.1

وحدة C++17 مستقلة لقراءة وتحليل وتحضير نماذج GLB 2.0 / glTF 2.0 لمحرك **AICHA ENGINE 0.1** (مستهدفة Android `armeabi-v7a`, API 21+, OpenGL ES 2.0).

## محتويات الحزمة
- `CMakeLists.txt`: ملف بناء CMake مستقل ينتج `aicha_glb_pipeline` (`aicha::glb_pipeline`) وهدف اختبارات Host `aicha_glb_tests`.
- `include/aicha/glb/`: الواجهات العامة للوحدة (`glb_types.hpp`, `glb_error.hpp`, `glb_limits.hpp`, `glb_vfs.hpp`, `glb_loader.hpp`, `glb_gles2_bridge.hpp`).
- `src/`: التنفيذ الكامل المفصول عن OpenGL ES 2.0 وSDL و`AAssetManager`.
- `tests/test_glb_pipeline.cpp`: اختبارات وحدة مستقلة بـ GLB Fixtures برمجية (تشمل Sparse Accessors، External URIs، Path Traversal Guard، Multi-Material، Node Hierarchy، والملفات التالفة/المبتورة).
- `third_party/`: ضع هنا `cgltf/cgltf.h` و`stb/stb_image.h` و`glm/` قبل البناء.

## خطوات البناء السريع (Host Tests)
```bash
cmake -S . -B build -G Ninja -DAICHA_GLB_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## خطوات البناء لـ Android ARM32 (`armeabi-v7a`)
```bash
cmake -S . -B build-arm32 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=armeabi-v7a \
  -DANDROID_PLATFORM=android-21 \
  -DAICHA_GLB_BUILD_TESTS=OFF
cmake --build build-arm32
```
