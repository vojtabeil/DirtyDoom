/* Dynamic music: file helpers and logging. */
#include "dm_util.h"
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace fs = std::filesystem;

namespace dm {

bool g_debug = false;

void log(const char *fmt, ...) {
    static std::mutex m;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lock(m);
    fprintf(stderr, "[dynmusic] %s\n", buf);
    fflush(stderr);
}

static fs::path toPath(const std::string &s) {
#if defined(_WIN32)
    return fs::u8path(s);
#else
    return fs::path(s);
#endif
}

static FILE *openRead(const std::string &path) {
#if defined(_WIN32)
    return _wfopen(toPath(path).wstring().c_str(), L"rb");
#else
    return fopen(path.c_str(), "rb");
#endif
}

static bool seek64(FILE *f, uint64_t off) {
#if defined(_WIN32)
    return _fseeki64(f, (long long)off, SEEK_SET) == 0;
#else
    return fseeko(f, (off_t)off, SEEK_SET) == 0;
#endif
}

bool readFileRange(const std::string &path, uint64_t offset, size_t len, std::vector<uint8_t> &out) {
    FILE *f = openRead(path);
    if (!f) return false;
    out.resize(len);
    bool ok = seek64(f, offset) && fread(out.data(), 1, len, f) == len;
    fclose(f);
    if (!ok) out.clear();
    return ok;
}

bool readWholeFile(const std::string &path, std::vector<uint8_t> &out) {
    uint64_t n = fileSize(path);
    if (n == 0 || n > (uint64_t)1 << 31) return false;
    return readFileRange(path, 0, (size_t)n, out);
}

bool fileExists(const std::string &path) {
    std::error_code ec;
    return fs::is_regular_file(toPath(path), ec);
}

bool dirExists(const std::string &path) {
    std::error_code ec;
    return fs::is_directory(toPath(path), ec);
}

uint64_t fileSize(const std::string &path) {
    std::error_code ec;
    auto n = fs::file_size(toPath(path), ec);
    return ec ? 0 : (uint64_t)n;
}

std::vector<std::string> listDir(const std::string &dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(toPath(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        auto u = it->path().filename().u8string();
        out.push_back(std::string(u.begin(), u.end()));
    }
    return out;
}

std::string lower(std::string s) {
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

} // namespace dm
