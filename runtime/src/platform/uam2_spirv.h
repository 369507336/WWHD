// (local) GLSL -> SPIR-V for uam2, the one step in front of drako3d's shader compiler: shared by the console
// (platform/uam2rt_switch2.cpp, libuam2rt) and the offline cache tool (tools/switch/dksh_cache/uam2_api.cpp, the uam2
// CLI), so a shader in shadercache_dksh.bin is compiled from the same SPIR-V the console would make. Two programs that
// draw the same mesh in several passes must place its vertices bit for bit alike (a less-or-equal depth test), so the
// two routes may not differ. The caller holds its glslang lock and has called glslang::InitializeProcess().
#pragma once

#include "uam_api.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <cstdint>
#include <string>
#include <vector>

namespace uam {
inline bool glsl_to_spirv(Stage stage, const char* glsl, std::vector<uint32_t>* words, std::string* log) {
    const EShLanguage lang = stage == Stage::Vertex     ? EShLangVertex
                             : stage == Stage::Fragment ? EShLangFragment
                             : stage == Stage::Geometry ? EShLangGeometry
                             : stage == Stage::TessCtrl ? EShLangTessControl
                             : stage == Stage::TessEval ? EShLangTessEvaluation
                                                        : EShLangCompute;
    glslang::TShader shader(lang);
    shader.setStrings(&glsl, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
    const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader.parse(GetDefaultResources(), 460, false, messages)) {
        *log = std::string("glslang: ") + shader.getInfoLog() + shader.getInfoDebugLog();
        return false;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages)) {
        *log = std::string("glslang: ") + program.getInfoLog();
        return false;
    }
    glslang::SpvOptions options;
    options.disableOptimizer = true;
    glslang::GlslangToSpv(*program.getIntermediate(lang), *words, &options);
    if (words->empty()) {
        *log = "glslang: no SPIR-V";
        return false;
    }
    return true;
}
}  // namespace uam
