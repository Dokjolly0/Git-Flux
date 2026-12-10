#pragma once

// Which repository files GitFlux hands to the operating system ("Open externally").
//
// Opening a file goes through the shell (ShellExecute on Windows, xdg-open / open elsewhere): for an
// executable or a script that means running it. Files come from repositories that may be untrusted, so only
// passive document formats are allowed; everything else (exe, bat, ps1, vbs, js, lnk, jar, html, macro-enabled
// Office files, unknown extensions...) is refused.

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace gf::desktop::services
{
    [[nodiscard]] inline bool isSafeToOpenExternally(const std::string_view fileName)
    {
        // Note: .svg/.svgz are intentionally excluded because on many systems they open in a browser
        // where embedded <script> tags execute (just like .html).
        static constexpr std::array<std::string_view, 46> kAllowed{
            // images (raster / static only)
            "png", "jpg", "jpeg", "gif", "bmp", "webp", "ico", "tif", "tiff", "avif", "heic", "heif",
            "psd",
            // documents (no macros)
            "pdf", "txt", "md", "markdown", "csv", "tsv", "docx", "xlsx", "pptx", "odt", "ods", "odp", "epub",
            // audio / video
            "mp3", "wav", "ogg", "flac", "m4a", "aac", "opus", "mp4", "m4v", "mov", "webm", "mkv", "avi",
            // fonts
            "ttf", "otf", "woff", "woff2",
            // archives that the shell only browses
            "zip", "7z", "tar"};

        const auto slash = fileName.find_last_of("/\\");
        const std::string_view base = slash == std::string_view::npos ? fileName : fileName.substr(slash + 1);
        const auto dot = base.rfind('.');
        if (dot == std::string_view::npos || dot + 1 >= base.size())
        {
            return false;
        }
        std::string ext(base.substr(dot + 1));
        std::ranges::transform(ext, ext.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // Windows ignores trailing dots and spaces ("run.exe." runs run.exe): they never reach here as an
        // allowed extension because the last segment is then empty or contains them.
        return std::ranges::find(kAllowed, ext) != kAllowed.end();
    }
} // namespace gf::desktop::services
