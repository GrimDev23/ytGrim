# yt2mp4 (C++ wrapper for yt-dlp/ffmpeg)

A tiny cross-platform C++ CLI that converts a YouTube URL to MP4 by invoking yt-dlp with ffmpeg.

## Prerequisites
- yt-dlp installed and on PATH
  - Windows: winget install yt-dlp.yt-dlp or pip install -U yt-dlp
- ffmpeg installed and on PATH
  - Windows: winget install Gyan.FFmpeg or choco install ffmpeg or download a static build and add to PATH
- CMake and a C++17 compiler (MSVC/Clang/GCC)

## Build (Windows PowerShell)
```powershell
cd C:\grim\work\pr01
cmake -S . -B build
cmake --build build --config Release
```

## Usage
```powershell
# Basic
./build/yt2mp4 "https://www.youtube.com/watch?v=dQw4w9WgXcQ"

# With output path
./build/yt2mp4 "<url>" --output "C:\\Videos\\myvideo.mp4"

# Keep best format (no forced mp4 recode)
./build/yt2mp4 "<url>" --format best
```

The tool prefers remuxing to MP4 (no re-encode) when possible; otherwise yt-dlp/ffmpeg will transcode.

## Notes
- This program does not bypass YouTube protections; it just orchestrates yt-dlp.
- Respect YouTube Terms of Service and local laws.
