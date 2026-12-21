#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// A translation catalog recognized among the changed files (task 7.8).
    struct CatalogInfo
    {
        /// "Qt Linguist", "gettext", "XLIFF", "Android strings", "Apple strings", "Flutter ARB", "Java properties",
        /// ".NET resources", "JSON" or "YAML".
        std::string format;
        /// Language code from the file's name or folder ("it", "pt-BR"), or from the catalog itself; empty if unknown.
        std::string language;

        auto operator<=>(const CatalogInfo&) const = default;
    };

    /// Recognizes translation catalogs and describes their change without a model (task 7.8).
    ///
    /// The name only chooses which check to run; the decision comes from the content: every changed line must
    /// read as the catalog's syntax, so a TypeScript file named like a Qt Linguist one (.ts) never matches. A
    /// format whose name is shared with other files (.json, .yml, .properties, .resx) also needs a language in
    /// the path: a locales/i18n/lang folder and a language code. In doubt the file is not a catalog: a missed
    /// catalog only costs reading time, a false one would hide code from the model.
    class TranslationCatalog
    {
    public:
        /// `excerpts`: the file's changed lines, each excerpt's text with its '+' and '-' markers.
        [[nodiscard]] static std::optional<CatalogInfo> detect(std::string_view path,
                                                               const std::vector<std::string_view>& excerpts);

        /// One line for the model: format, language, entries added, changed and removed, and the first new
        /// source texts, e.g.
        /// "src/i18n/app_it.ts: Qt Linguist translations (it), 25 entries added, 1 changed. New texts: "Approve", ..."
        [[nodiscard]] static std::string describe(std::string_view displayPath, const CatalogInfo& info,
                                                  const std::vector<std::string_view>& excerpts);

        /// Language code in a path: a file name part (app_it.ts, messages_pt_BR.properties, it.po, Strings.it-IT.resx)
        /// or a folder (values-it, it.lproj, locales/it). Empty when none.
        [[nodiscard]] static std::string languageOf(std::string_view path);
    };
} // namespace gf::ai::bl
