// game:: options/language glue for Android: the four functions src/common/options.h
// declares (kept from the Black host) that no Darkwatch hook defines. The Windows xbexbe
// build never needed them — it has no Black host files — but the Android host does:
// native/vulkan.cpp reads Opt().fog/bloom/screen_filter/anti_aliasing/hdr, native/touch.cpp
// reads Opt().walk_speed/keys and HudShown(), and the host panel (menu.cpp, translations.cpp)
// reads Opt().audio_output/dynamic_resolution and the boot language. Without these the link
// fails with four undefined symbols (v1 build).
//
// Semantics, each documented where it matters:
//  - Opt(): one live Options instance, Black's shape. The host panel and renderer read it
//    live every frame, so panel toggles apply at once — but nothing persists it: Darkwatch's
//    kGame.options is empty and kGame.load/save never touch these fields, so a restart
//    resets them to Options{} defaults. Persisting them is a follow-up, not a silent stub.
//  - BootLanguage(): latched from Opt().language at first call, Black's shape. Nothing
//    loads o.language from the toml in this build, so it latches "int" (English) unless the
//    panel changed it first.
//  - LanguageAvailable(code): membership in game::kLanguages. Black checked language
//    catalogues on disc; here the panel translations are COMPILED IN (translations.cpp
//    kEntries carries fra/deu/ita/esp/ind, falling back to English per entry), so every
//    code in kLanguages is available. This is the host panel's language only — it has
//    nothing to do with darkwatch::language, the game's own text translation, which loads
//    language/<code>/language_text.bin from disc under its own setting.
//  - HudShown(): true. Black timed the HUD's last draw (250 ms); the Darkwatch hooks have
//    no such signal (graphics_hud.cpp has no draw timestamp), and wiring one would be new
//    instrumentation, not a build fix. ShaolinMonks-Android does the same. Effect: touch
//    buttons show whenever the game is not in a menu.
#include <algorithm>
#include <string>

#include "common/options.h"

namespace game {

Options& Opt() {
    static Options o;
    return o;
}

const std::string& BootLanguage() {
    static const std::string language = Opt().language;
    return language;
}

bool HasLanguages() {
    // Any non-English panel language is compiled in (see LanguageAvailable).
    return true;
}

bool LanguageAvailable(const std::string& code) {
    return std::find(std::begin(kLanguages), std::end(kLanguages), code) != std::end(kLanguages);
}

bool HudShown() { return true; }

}  // namespace game
