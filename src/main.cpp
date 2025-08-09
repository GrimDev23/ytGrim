#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;

std::string escapeForShell(const std::string &s) {
#ifdef _WIN32
    // For cmd.exe: wrap in double quotes and escape embedded quotes
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\""; else out += c;
    }
    out += "\"";
    return out;
#else
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''"; else out += c;
    }
    out += "'";
    return out;
#endif
}

int runCommand(const std::string &cmd) {
#ifdef _WIN32
    // Execute directly via cmd.exe rules (std::system already uses cmd /c)
    std::string fullCmd = cmd;
#else
    std::string fullCmd = cmd;
#endif
    std::cout << "[exec] " << fullCmd << std::endl;
    return std::system(fullCmd.c_str());
}

bool parseQualityHeight(const std::string &qualityArg, int &outHeight) {
    // Accept values like "1080p", "1080", "720p", etc.
    std::string s = qualityArg;
    if (!s.empty() && (s.back() == 'p' || s.back() == 'P')) {
        s.pop_back();
    }
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    try {
        int h = std::stoi(s);
        if (h <= 0) return false;
        outHeight = h;
        return true;
    } catch (...) {
        return false;
    }
}

void ensureDirectoryExists(const fs::path &dir) {
    if (dir.empty()) return;
    std::error_code ec;
    fs::create_directories(dir, ec);
}

void printUsage(const char *prog) {
    std::cerr << "Usage: " << prog << " <YouTube URL> [--output <file-or-dir>] [--dir <dir>] [--format <mp4|best>] [--quality <360|480|720|1080|1440|2160>]" << std::endl;
    std::cerr << "Requires yt-dlp and ffmpeg in PATH." << std::endl;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::string url;
    std::string outputPath; // file path or directory; if empty, defaults to C:\\grim\\ytVidoes
    std::string outputDir;  // force treat as directory even if it looks like a file
    int desiredHeight = -1; // not set
    // Minimal options: no cookies/client/format handling

    url = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--output" || arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << std::endl;
                return 1;
            }
            outputPath = argv[++i];
        } else if (arg == "--dir" || arg == "--output-dir" || arg == "-d") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << std::endl;
                return 1;
            }
            outputDir = argv[++i];
        } else if (arg == "--quality" || arg == "-q") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << std::endl;
                return 1;
            }
            std::string q = argv[++i];
            if (!parseQualityHeight(q, desiredHeight)) {
                std::cerr << "Invalid quality value: " << q << std::endl;
                return 1;
            }
        } else if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown arg: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }

    // Build yt-dlp command (minimal: only quality filter and output template)
    std::ostringstream cmd;
    cmd << "yt-dlp ";

    // Determine output template and ensure directory exists
    std::string outputTemplate;
    if (!outputDir.empty()) {
        fs::path outDir = fs::path(outputDir);
        ensureDirectoryExists(outDir);
        outputTemplate = (outDir / "%(title)s.%(ext)s").string();
    } else if (!outputPath.empty()) {
        // Treat as directory if ends with slash/backslash OR has no extension
        fs::path outPath = fs::path(outputPath);
        bool isDirectoryHint = outputPath.back() == '/' || outputPath.back() == '\\';
        bool hasExtension = outPath.has_extension();
        if (isDirectoryHint || !hasExtension) {
            fs::path outDir = outPath;
            ensureDirectoryExists(outDir);
            outputTemplate = (outDir / "%(title)s.%(ext)s").string();
        } else {
            // Explicit file path
            std::string templatePath = outputPath;
            fs::path parent = fs::path(templatePath).parent_path();
            ensureDirectoryExists(parent);
            outputTemplate = templatePath;
        }
    } else {
        // Default directory
        fs::path defaultDir = fs::path("C:/grim/ytVidoes");
        ensureDirectoryExists(defaultDir);
        outputTemplate = (defaultDir / "%(title)s.%(ext)s").string();
    }
    cmd << "-o " << escapeForShell(outputTemplate) << " ";

    // No container/codec forcing; let yt-dlp choose best available

    if (desiredHeight > 0) {
        std::ostringstream fmt;
        // Prefer separate best video+audio up to desired height; fallback to single best up to height
        fmt << "bv*[height<=" << desiredHeight << "]+ba/best[height<=" << desiredHeight << "]";
        cmd << "-f " << escapeForShell(fmt.str()) << " ";
    }

    // Force newline updates to simplify progress parsing
    cmd << " --newline ";
    cmd << escapeForShell(url);
    // No extra flags (keep minimal)

    int code = runCommand(cmd.str());
    if (code != 0) {
        std::cerr << "Download or conversion failed with exit code " << code << std::endl;
        return code;
    }

    std::cout << "Done." << std::endl;
    return 0;
}


