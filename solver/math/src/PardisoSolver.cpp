#include "PardisoSolver.h"

#include <array>
#include <stdexcept>
#include <string>

#ifdef _WIN64
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <sstream>
#endif

namespace linalg {
namespace {
struct Runtime {
    using Init = void (*)(void *, const int *, int *);
    using Run = void (*)(void *, const int *, const int *, const int *, const int *, const int *, const void *,
                         const int *, const int *, int *, const int *, int *, const int *, void *, void *, int *);
    Init init = nullptr;
    Run run = nullptr;
};

#ifdef _WIN64
std::wstring environment(const wchar_t *name) {
    const auto n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n)
        return {};
    std::wstring value(n, L'\0');
    const auto size = GetEnvironmentVariableW(name, value.data(), n);
    return size < n ? value.substr(0, size) : std::wstring{};
}

std::filesystem::path modulePath(HMODULE module) {
    std::wstring path(32768, L'\0');
    const auto size = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    return size && size < path.size() ? path.substr(0, size) : std::wstring{};
}

Runtime loadFrom(const std::filesystem::path &path, bool bundled) {
    if (!path.is_absolute())
        return {};
    constexpr DWORD flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
    for (const std::wstring suffix : {L".3.dll", L".2.dll"}) {
        const auto dll = path / (L"mkl_rt" + suffix);
        if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES ||
            GetFileAttributesW((path / (L"mkl_core" + suffix)).c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        // 单一入口库会延迟加载线程层。提前从同一目录加载，确保 OpenMP 不依赖系统 PATH。
        HMODULE thread = nullptr;
        if (bundled) {
            if (GetFileAttributesW((path / L"libiomp5md.dll").c_str()) == INVALID_FILE_ATTRIBUTES)
                return {};
            thread = LoadLibraryExW((path / (L"mkl_intel_thread" + suffix)).c_str(), nullptr, flags);
            if (!thread)
                return {};
        }
        const auto module = LoadLibraryExW(dll.c_str(), nullptr, flags);
        if (module) {
            const auto init = reinterpret_cast<Runtime::Init>(GetProcAddress(module, "pardisoinit"));
            const auto run = reinterpret_cast<Runtime::Run>(GetProcAddress(module, "pardiso"));
            if (init && run)
                return {init, run};  // MKL 线程池跨分析步复用，运行库保留到进程退出。
            FreeLibrary(module);
        }
        if (thread)
            FreeLibrary(thread);
    }
    return {};
}
#endif

Runtime loadRuntime() {
#ifdef _WIN64
    // 只在明确配置的绝对路径中查找，避免从当前 INP 工作目录加载 DLL。
    const auto layer = environment(L"MKL_INTERFACE_LAYER");
    if (!layer.empty() && _wcsicmp(layer.c_str(), L"LP64") != 0)
        return {};
    const auto threading = environment(L"MKL_THREADING_LAYER");
    if (!threading.empty() && _wcsicmp(threading.c_str(), L"INTEL") != 0)
        return {};
    auto dirs = environment(L"CAE_MKL_DIR");
    if (dirs.empty()) {
        const auto bundled = modulePath(nullptr).parent_path() / L"mkl";
        if (bundled.is_absolute() && GetFileAttributesW(bundled.c_str()) != INVALID_FILE_ATTRIBUTES)
            return loadFrom(bundled, true);
        const auto root = environment(L"MKLROOT");
        if (!root.empty())
            dirs = root + L"/bin;" + root + L"/redist/intel64;";
        dirs += environment(L"PATH");
    }
    std::wistringstream paths(dirs);
    std::wstring dir;
    while (std::getline(paths, dir, L';')) {
        if (const auto api = loadFrom(dir, false); api.run)
            return api;
    }
#endif
    return {};
}

const Runtime &runtime() {
    static const auto api = loadRuntime();
    return api;
}
}  // namespace

struct PardisoSolver::State {
    std::array<void *, 64> handle{};
    std::array<int, 64> parameters{};
    SparseMatrixX lower;
    int n = 0;
    const int type = 2;  // real symmetric positive definite

    int call(int phase, int columns, double *b, double *x) {
        const int one = 1, quiet = 0;
        int error = 0;
        runtime().run(handle.data(), &one, &one, &type, &phase, &n, lower.valuePtr(), lower.outerIndexPtr(),
                      lower.innerIndexPtr(), nullptr, &columns, parameters.data(), &quiet, b, x, &error);
        return error;
    }

    ~State() {
        if (n)
            call(-1, 1, nullptr, nullptr);
    }
};

bool PardisoSolver::available() { return runtime().run != nullptr; }

#ifdef _WIN64
bool PardisoSolver::bundledRuntimeLoaded() {
    const auto dir = modulePath(nullptr).parent_path() / L"mkl";
    for (const auto name : {L"mkl_rt.3.dll", L"mkl_core.3.dll", L"mkl_intel_thread.3.dll", L"libiomp5md.dll"}) {
        const auto module = GetModuleHandleW(name);
        if (!module || modulePath(module).parent_path() != dir)
            return false;
    }
    return true;
}
#endif

PardisoSolver::PardisoSolver() {
    if (!available())
        throw std::runtime_error("Intel MKL PARDISO 不可用");
}

PardisoSolver::~PardisoSolver() = default;

void PardisoSolver::factorize(const SparseMatrixX &matrix) {
    if (matrix.rows() == 0 || matrix.rows() != matrix.cols())
        throw std::invalid_argument("PARDISO requires a nonempty square matrix");
    state_.reset();
    auto state = std::make_unique<State>();
    // Eigen 下三角 CSC 正好是对称矩阵上三角的 CSR，保留数组供回代使用。
    state->lower = matrix.triangularView<Eigen::Lower>();
    state->lower.makeCompressed();
    runtime().init(state->handle.data(), &state->type, state->parameters.data());
    state->parameters[34] = 1;  // zero-based CSR
    state->n = static_cast<int>(matrix.rows());
    const int error = state->call(12, 1, nullptr, nullptr);
    if (error == -4)
        throw std::domain_error("PARDISO 分解失败，请检查约束和刚度正定性");
    if (error)
        throw std::runtime_error("PARDISO 分解失败，错误码 " + std::to_string(error));
    state_ = std::move(state);
}

Eigen::MatrixXd PardisoSolver::solveBlock(const Eigen::MatrixXd &rhs) const {
    if (!state_ || rhs.rows() != state_->n || !rhs.cols())
        throw std::invalid_argument("PARDISO right-hand side dimensions do not match");
    Eigen::MatrixXd b = rhs;
    Eigen::MatrixXd x(rhs.rows(), rhs.cols());
    const int error = state_->call(33, static_cast<int>(rhs.cols()), b.data(), x.data());
    if (error || !x.allFinite())
        throw std::runtime_error("PARDISO 回代失败，错误码 " + std::to_string(error));
    return x;
}

VectorX PardisoSolver::solve(const VectorX &rhs) const {
    const auto x = solveBlock(Eigen::Map<const Eigen::VectorXd>(rhs.data(), rhs.size()));
    return {x.data(), x.data() + x.size()};
}
}  // namespace linalg
