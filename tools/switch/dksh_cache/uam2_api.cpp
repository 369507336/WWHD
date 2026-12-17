#include "uam_api.h"
#include "uam2_spirv.h"  // (local) the console's GLSL -> SPIR-V, shared

#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

extern char** environ;

namespace uam {
namespace {

std::string exe() { return UAM2_EXE; }

const char* stage_name(Stage s) {
    switch (s) {
        case Stage::Vertex: return "vert";
        case Stage::TessCtrl: return "tess_ctrl";
        case Stage::TessEval: return "tess_eval";
        case Stage::Geometry: return "geom";
        case Stage::Fragment: return "frag";
        case Stage::Compute: return "comp";
    }
    return "vert";
}

bool read_file(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

std::string temp_file(const char* suffix) {
    const char* dir = getenv("TMPDIR");
    std::string t = std::string(dir && *dir ? dir : "/tmp") + "/wwhd_uam2_XXXXXX" + suffix;
    const int fd = mkstemps(t.data(), int(strlen(suffix)));
    if (fd < 0) return {};
    close(fd);
    return t;
}

}  // namespace

// (local) The console compiles a shader as GLSL -> SPIR-V (glslang) -> libuam2rt (platform/uam2rt_switch2.cpp); this
// tool does the same with the same conversion (uam2_spirv.h) and the uam2 CLI on the SPIR-V, which runs the same
// compile code as libuam2rt. Compiled from GLSL instead (uam2's own GLSL front end), a program could round a vertex
// differently from the console's compile of another program drawing the same mesh (depth flicker).
std::mutex g_glslang;
bool g_glslang_ready = false;

void init(bool) {
    struct stat st;
    if (stat(exe().c_str(), &st) != 0 || !(st.st_mode & S_IXUSR))
        fprintf(stderr, "dksh_cache: uam2 not found at %s\n", exe().c_str());
    std::lock_guard lock(g_glslang);
    if (!g_glslang_ready) g_glslang_ready = glslang::InitializeProcess();
}
void set_dual_issue(bool) {}
void shutdown() {
    std::lock_guard lock(g_glslang);
    if (g_glslang_ready) glslang::FinalizeProcess();
    g_glslang_ready = false;
}

Result compile(Stage stage, const char* glsl) {
    Result r;
    std::vector<uint32_t> words;
    {
        std::lock_guard lock(g_glslang);
        if (!g_glslang_ready) {
            r.log = "glslang: not initialized";
            return r;
        }
        if (!glsl_to_spirv(stage, glsl, &words, &r.log)) return r;
    }
    const std::string in = temp_file(".spv"), out = temp_file(".dksh"), log = temp_file(".log");
    if (in.empty() || out.empty() || log.empty()) {
        r.log = std::string("cannot create a temporary file: ") + strerror(errno);
        for (const std::string* p : {&in, &out, &log})
            if (!p->empty()) unlink(p->c_str());
        return r;
    }
    {
        std::ofstream f(in, std::ios::binary);
        f.write(reinterpret_cast<const char*>(words.data()), std::streamsize(words.size() * 4));  // (uam2: SPIR-V by its magic)
    }
    const std::string bin = exe();
    const char* argv[] = {bin.c_str(), "-s", stage_name(stage), "-o", out.c_str(), in.c_str(), nullptr};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, log.c_str(), O_WRONLY | O_TRUNC, 0);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    pid_t pid = 0;
    int status = 0;
    const int rc = posix_spawn(&pid, bin.c_str(), &fa, nullptr, const_cast<char* const*>(argv), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) {
        r.log = "cannot run " + bin + ": " + strerror(rc);
    } else {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        read_file(log, &r.log);
        std::string dksh;
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && read_file(out, &dksh) && !dksh.empty()) {
            r.ok = true;
            r.dksh.assign(dksh.begin(), dksh.end());
        } else if (WIFSIGNALED(status)) {
            r.log += "\nuam2 ended by signal " + std::to_string(WTERMSIG(status));
        } else if (r.log.empty()) {
            r.log = "uam2 failed without a message (exit " + std::to_string(WEXITSTATUS(status)) + ")";
        }
    }
    unlink(in.c_str());
    unlink(out.c_str());
    unlink(log.c_str());
    return r;
}

}  // namespace uam
