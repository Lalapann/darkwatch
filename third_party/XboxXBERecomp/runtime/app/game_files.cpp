// The game in assets: its files, or a disc image (.iso) with this executable's xbe on it. The xbe must be the one
// this executable was recompiled from; another release's would run its own data under this code.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <set>
#include <stdexcept>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"
#include "kernel/crypto.h"
#include "kernel/disc.h"

extern const char kImageSha1[];  // the xbe recompiled into this executable, written by CMake
extern const unsigned long long kImageSize;

namespace app {

namespace {

namespace fs = std::filesystem;

// assets beside the exe or in any folder above it (the build output)
#ifndef XBE_RELEASE
fs::path FindAssets() {
    auto dir = ExeDir();
    std::error_code ec;
    for (int i = 0; i < 6; i++) {
        if (fs::is_directory(dir / "assets", ec)) return dir / "assets";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}
#endif

std::string Sha1(const std::vector<uint8_t>& data) {
    alignas(8) uint8_t ctx[128];
    uint8_t digest[20];
    crypto::ShaInit(ctx);
    crypto::ShaUpdate(ctx, data.data(), data.size());
    crypto::ShaFinal(ctx, digest);
    std::string hex;
    for (uint8_t b : digest) {
        hex += "0123456789abcdef"[b >> 4];
        hex += "0123456789abcdef"[b & 15];
    }
    return hex;
}

bool ReadHostFile(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

bool FindDirectDisc(const fs::path& marker, GameFiles& game) {
    try {
        // This receipt is written only after the launcher verifies and prepares the source.
        constexpr size_t kMaxMarker = 16 * 1024;
        if (!fs::is_regular_file(fs::symlink_status(marker))) throw std::runtime_error("invalid receipt");
        std::ifstream stream(marker, std::ios::binary);
        std::string text(kMaxMarker + 1, '\0');
        stream.read(text.data(), std::streamsize(text.size()));
        const auto count = stream.gcount();
        if (!stream.eof() || count <= 0 || count > kMaxMarker) throw std::runtime_error("invalid receipt size");
        text.resize(size_t(count));
        const auto receipt = toml::parse(text);
        const auto source = receipt["path"].value<std::string>();
        const auto* declared = receipt["overrides"].as_array();
        if (receipt["schema_version"].value_or(0) != 1 || !source || source->empty() ||
                source->find('\0') != std::string::npos || !declared || declared->size() > 32)
            throw std::runtime_error("invalid receipt fields");
        const auto iso = fs::u8path(*source);
        if (!iso.is_absolute() || !fs::is_regular_file(iso)) throw std::runtime_error("missing source image");
        const auto assets = ExeDir() / "assets";
        std::set<std::string> seen;
        std::vector<std::string> overrides;
        for (const auto& node : *declared) {
            auto name = node.value<std::string>();
            if (!name || name->empty() || name->size() > 255 || *name == "." || *name == ".." ||
                    name->back() == '.' || name->back() == ' ' ||
                    name->find_first_of("/\\:<>\"|?*") != std::string::npos ||
                    std::any_of(name->begin(), name->end(), [](unsigned char c) { return c < 32; }))
                throw std::runtime_error("invalid prepared filename");
            std::string key = *name;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return char(std::toupper(c)); });
            if (!seen.insert(key).second || !fs::is_regular_file(fs::symlink_status(assets / fs::u8path(*name))))
                throw std::runtime_error("missing or duplicate prepared file");
            overrides.push_back(std::move(*name));
        }
        std::vector<uint8_t> local_xbe;
        if (fs::file_size(assets / IMAGE_XBE) != kImageSize || !ReadHostFile(assets / IMAGE_XBE, local_xbe) ||
                local_xbe.size() != kImageSize || Sha1(local_xbe) != kImageSha1)
            throw std::runtime_error("invalid prepared executable");
        auto disc = std::make_unique<kernel::Disc>();
        std::string error;
        if (!disc->Open(iso, error)) throw std::runtime_error("unreadable source image");
        const auto* entry = disc->Find(IMAGE_XBE);
        std::vector<uint8_t> xbe;
        if (!entry || entry->dir || entry->size != kImageSize || !disc->Load(IMAGE_XBE, xbe) ||
                Sha1(xbe) != kImageSha1) throw std::runtime_error("unsupported source executable");
        disc->SetOverrides(std::move(overrides));
        game = {assets, std::move(xbe)};
        kernel::MountDisc(std::move(disc));
        return true;
    } catch (const std::exception& error) {
        LOGE("direct ISO: %s", error.what());
        if (!PreparingShaders()) MessageBoxW(nullptr,
            L"The selected Xbox ISO or its prepared files are missing or invalid. Keep the ISO available and use the launcher to select it again or verify the installation.",
            kGame.short_title, MB_ICONERROR);
        return false;
    }
}

}  // namespace

bool FindGame(GameFiles& game) {
    const auto marker = ExeDir() / "disc-source.toml";
    std::error_code marker_error;
    if (fs::symlink_status(marker, marker_error).type() != fs::file_type::not_found)
        return FindDirectDisc(marker, game);
#ifdef XBE_RELEASE
    // Only the launcher's verified installation is admitted; no developer fallback or override.
    const fs::path assets = ExeDir() / "assets";
    std::error_code ec;
    const auto size = fs::file_size(assets / IMAGE_XBE, ec);
    std::vector<uint8_t> xbe;
    if (!ec && size == kImageSize && ReadHostFile(assets / IMAGE_XBE, xbe) &&
        xbe.size() == kImageSize && Sha1(xbe) == kImageSha1) {
        game = {assets, std::move(xbe)};
        kernel::MountDisc(nullptr);
        return true;
    }
    if (!PreparingShaders()) MessageBoxW(nullptr, L"The installed game files are missing or do not match this version. Open the launcher and import or verify your ISO.",
                kGame.short_title, MB_ICONERROR);
    return false;
#else
    fs::path assets = FindAssets();
    std::vector<fs::path> isos;
    std::error_code ec;
    if (!assets.empty())
        for (auto& e : fs::directory_iterator(assets, ec)) {
            std::wstring ext = e.path().extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
            if (ext == L".iso" && e.is_regular_file(ec)) isos.push_back(e.path());
        }
    std::sort(isos.begin(), isos.end());

    // the first copy with this xbe wins, the extracted files before any image; another release is kept to offer
    GameFiles other;
    std::unique_ptr<kernel::Disc> other_disc;
    fs::path other_name;
    auto consider = [&](const fs::path& name, std::vector<uint8_t> xbe, std::unique_ptr<kernel::Disc> disc) {
        std::string sha = Sha1(xbe);
        bool match = sha == kImageSha1;
        LOGR("Game: %s in %s, sha1 %s%s", IMAGE_XBE, name.string().c_str(), sha.c_str(), match ? "" : ", another release");
        if (match) {
            game = {assets, std::move(xbe)};
            kernel::MountDisc(std::move(disc));
            return true;
        }
        if (other_name.empty()) {
            other = {assets, std::move(xbe)};
            other_disc = std::move(disc);
            other_name = name;
        }
        return false;
    };

    std::vector<uint8_t> xbe;
    if (!assets.empty() && ReadHostFile(assets / IMAGE_XBE, xbe) && consider(assets, std::move(xbe), nullptr)) return true;
    for (const fs::path& iso : isos) {
        auto disc = std::make_unique<kernel::Disc>();
        std::string error;
        if (!disc->Open(iso, error)) {
            LOGW("game: %s: %s", iso.string().c_str(), error.c_str());
            continue;
        }
        if (!disc->Load(IMAGE_XBE, xbe)) {
            LOGW("game: %s has no %s", iso.string().c_str(), IMAGE_XBE);
            continue;
        }
        if (consider(iso, std::move(xbe), std::move(disc))) return true;
    }

    if (PreparingShaders()) return false;
    if (other_name.empty()) {
        MessageBoxW(nullptr, kGame.missing, kGame.short_title, MB_ICONERROR);
        return false;
    }
    std::wstring text = other_name.filename().wstring() +
                        L" is a different release of the game than this build was made from, and will most likely "
                        L"crash.\n\nStart it anyway?";
    if (MessageBoxW(nullptr, text.c_str(), kGame.short_title, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) return false;
    game = std::move(other);
    kernel::MountDisc(std::move(other_disc));
    return true;
#endif
}

}  // namespace app
