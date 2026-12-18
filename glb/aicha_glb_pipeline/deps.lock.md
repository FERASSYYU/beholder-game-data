# AICHA GLB ASSET PIPELINE 0.1 — Dependencies Lock

| المكتبة | المرجع / الإصدار المقترح | الترخيص | ملاحظات ARM32 / GLES2 |
| :--- | :--- | :--- | :--- |
| **cgltf** | `jkuhlmann/cgltf` (ثبّت Commit أو Release محدد في `third_party/cgltf/cgltf.h`) | MIT | يُعرَّف `CGLTF_IMPLEMENTATION` في وحدة ترجمة واحدة فقط (`src/glb_loader.cpp`). |
| **stb_image** | `nothings/stb` (`third_party/stb/stb_image.h`, ثبّت Commit) | MIT / Public Domain | عرّف `STBI_NO_HDR` و`STBI_NO_LINEAR` و`STBI_NO_PIC` و`STBI_NO_PNM` لتقليص الحجم؛ استخدم `stbi_load_from_memory`. |
| **GLM** | `g-truc/glm` (Header-only, `0.9.9.8+` أو `1.0.x` في `third_party/glm`) | MIT | تجنب تفعيل SIMD غير مضبوط على `armeabi-v7a`. |
