#include "uam_api.h"

#include <uam2rt.h>

#include "uam2_spirv.h"

#include <cstdlib>
#include <mutex>

namespace uam {
static_assert(int(Stage::Vertex) == Uam2rtStage_Vertex && int(Stage::TessCtrl) == Uam2rtStage_TessCtrl &&
              int(Stage::TessEval) == Uam2rtStage_TessEval && int(Stage::Geometry) == Uam2rtStage_Geometry &&
              int(Stage::Fragment) == Uam2rtStage_Fragment && int(Stage::Compute) == Uam2rtStage_Compute);
namespace {
std::mutex glslangMutex;
bool glslangReady = false;
bool uam2Ready = false;

// (local) the conversion itself is shared with the offline cache tool (uam2_spirv.h): the same SPIR-V either way
bool to_spirv(Stage stage, const char* glsl, std::vector<uint32_t>* words, std::string* log) {
    std::lock_guard lock(glslangMutex);
    if (!glslangReady) {
        *log = "glslang: not initialized";
        return false;
    }
    return glsl_to_spirv(stage, glsl, words, log);
}
}  // namespace

void init(bool) {
    {
        std::lock_guard lock(glslangMutex);
        if (!glslangReady) glslangReady = glslang::InitializeProcess();
    }
    if (!uam2Ready) uam2Ready = uam2rt_init();
}

void set_dual_issue(bool) {}

void shutdown() {
    if (uam2Ready) uam2rt_exit();
    uam2Ready = false;
    std::lock_guard lock(glslangMutex);
    if (glslangReady) glslang::FinalizeProcess();
    glslangReady = false;
}

Result compile(Stage stage, const char* glsl) {
    Result r;
    if (!uam2Ready) {
        r.log = "uam2rt: not initialized";
        return r;
    }
    std::vector<uint32_t> words;
    if (!to_spirv(stage, glsl, &words, &r.log)) return r;
    size_t size = 0;
    char* log = nullptr;
    void* dksh = uam2rt_compile_spirv(words.data(), words.size(), static_cast<Uam2rtStage>(stage), "main", nullptr, 0,
                                      &size, &log);
    if (log) {
        r.log = log;
        free(log);
    }
    if (dksh) {
        const uint8_t* p = static_cast<const uint8_t*>(dksh);
        r.dksh.assign(p, p + size);
        free(dksh);
        r.ok = !r.dksh.empty();
    }
    return r;
}

}  // namespace uam
