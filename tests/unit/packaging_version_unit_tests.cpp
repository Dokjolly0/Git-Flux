#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

namespace
{
    std::filesystem::path repoRoot()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
    }

    std::string readTextFile(const std::filesystem::path& path)
    {
        std::ifstream ifs(path, std::ios::binary);
        REQUIRE(ifs.is_open());
        std::ostringstream oss;
        oss << ifs.rdbuf();
        return oss.str();
    }

    std::string extractFirstMatch(const std::string& content, const std::string& pattern)
    {
        const std::regex re(pattern);
        std::smatch match;
        REQUIRE(std::regex_search(content, match, re));
        REQUIRE(match.size() >= 2);
        return match[1].str();
    }
} // namespace

TEST_CASE("Packaging manifests and scripts stay aligned with CMakeLists.txt project version",
          "[unit][packaging][version]")
{
    const auto root = repoRoot();

    // Single source of truth: project(GitFlux VERSION X.Y.Z ...)
    const std::string cmakeText = readTextFile(root / "CMakeLists.txt");
    const std::string version =
        extractFirstMatch(cmakeText, R"(project\(\s*GitFlux[\s\S]*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+))");
    REQUIRE_FALSE(version.empty());

    // Dotted 4-part and comma-separated Windows RC forms (e.g. 0.3.0 -> 0.3.0.0 / 0,3,0,0)
    const std::string versionDot4 = version + ".0";
    std::string versionComma4 = versionDot4;
    for (char& ch : versionComma4)
    {
        if (ch == '.') ch = ',';
    }

    // Declarative packaging manifests must match CMakeLists.txt
    CHECK(extractFirstMatch(readTextFile(root / "packaging/arch/PKGBUILD"), R"(pkgver=([0-9]+\.[0-9]+\.[0-9]+))") ==
          version);
    CHECK(extractFirstMatch(readTextFile(root / "packaging/rpm/git-flux.spec"),
                            R"(Version:\s+([0-9]+\.[0-9]+\.[0-9]+))") == version);
    CHECK(extractFirstMatch(readTextFile(root / "packaging/windows/git-flux.iss"),
                            R"re(#define\s+AppVersion\s+"([0-9]+\.[0-9]+\.[0-9]+)")re") == version);

    const std::string rcText = readTextFile(root / "packaging/windows/git-flux.rc");
    CHECK(rcText.find("FILEVERSION " + versionComma4) != std::string::npos);
    CHECK(rcText.find("PRODUCTVERSION " + versionComma4) != std::string::npos);
    CHECK(rcText.find("\"FileVersion\", \"" + versionDot4 + "\\0\"") != std::string::npos);
    CHECK(rcText.find("\"ProductVersion\", \"" + versionDot4 + "\\0\"") != std::string::npos);

    // WinGet manifests
    CHECK(extractFirstMatch(readTextFile(root / "packaging/winget/Dokjolly0.GitFlux.yaml"),
                            R"(PackageVersion:\s+([0-9]+\.[0-9]+\.[0-9]+))") == version);
    const std::string wingetInstaller = readTextFile(root / "packaging/winget/Dokjolly0.GitFlux.installer.yaml");
    CHECK(extractFirstMatch(wingetInstaller, R"(PackageVersion:\s+([0-9]+\.[0-9]+\.[0-9]+))") == version);
    CHECK(wingetInstaller.find("/v" + version + "/git-flux-" + version + "-windows-x64.zip") != std::string::npos);

    const std::string wingetLocale = readTextFile(root / "packaging/winget/Dokjolly0.GitFlux.locale.en-US.yaml");
    CHECK(extractFirstMatch(wingetLocale, R"(PackageVersion:\s+([0-9]+\.[0-9]+\.[0-9]+))") == version);
    CHECK(wingetLocale.find("/releases/tag/v" + version) != std::string::npos);

    // Packaging scripts derive version dynamically rather than hardcoding stale versions
    CHECK(std::filesystem::is_regular_file(root / "scripts/package/read_version.sh"));
    CHECK(readTextFile(root / "scripts/package/package_macos.sh").find("read_version.sh") != std::string::npos);
    // The Linux packages all take it from linux_common.sh
    CHECK(readTextFile(root / "scripts/package/linux_common.sh").find("read_version.sh") != std::string::npos);
    for (const char* script : {"build_appdir.sh", "package_appimage.sh", "package_tarball.sh", "package_deb.sh",
                               "package_rpm.sh", "package_arch.sh", "package_all_linux.sh"})
    {
        INFO(script);
        CHECK(readTextFile(root / "scripts/package" / script).find("source \"$(cd \"$(dirname \"${BASH_SOURCE[0]}\")\" && pwd)/linux_common.sh\"") !=
              std::string::npos);
    }
    CHECK(readTextFile(root / "scripts/package/generate_pages.sh").find("read_version.sh") != std::string::npos);
    CHECK(readTextFile(root / "scripts/package/package_windows.ps1").find("CMakeLists.txt") != std::string::npos);
    CHECK(readTextFile(root / ".github/workflows/release.yml").find("read_version.sh") != std::string::npos);
}

TEST_CASE("The Qt version in .qt-version is the minimum CMake asks for", "[unit][packaging][version]")
{
    const auto root = repoRoot();
    std::string pinned = readTextFile(root / ".qt-version");
    while (!pinned.empty() && std::isspace(static_cast<unsigned char>(pinned.back()))) pinned.pop_back();
    REQUIRE(std::regex_match(pinned, std::regex(R"([0-9]+\.[0-9]+\.[0-9]+)")));
    const std::string majorMinor = pinned.substr(0, pinned.rfind('.'));

    // Every find_package(Qt6 ...) names the same major.minor as the version CI and the release install
    const std::string cmakeText = readTextFile(root / "CMakeLists.txt");
    const std::regex findQt(R"(find_package\(Qt6\s+([0-9]+\.[0-9]+)\s)");
    int found = 0;
    for (auto it = std::sregex_iterator(cmakeText.begin(), cmakeText.end(), findQt); it != std::sregex_iterator();
         ++it)
    {
        ++found;
        CHECK((*it)[1].str() == majorMinor);
    }
    CHECK(found >= 2);
    CHECK_FALSE(std::regex_search(cmakeText, std::regex(R"(find_package\(Qt6\s+REQUIRED)")));
}
