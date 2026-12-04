#pragma once

#include <QLocale>
#include <QObject>

#include <functional>
#include <memory>

#ifndef Q_MOC_RUN
#include "core/modules/settings/bo/app_language.hpp"
#else
namespace gf::settings::bo
{
    enum class AppLanguage;
}
#endif

class QQmlEngine;
class QTranslator;

namespace gf::desktop
{
    /// Applies the UI language at runtime: installs the matching QTranslator, tracks the active
    /// QLocale and asks the QML engine to re-evaluate every qsTr() binding.
    /// Does not mutate QLocale::setDefault() at runtime because Qt 6 documents it as non-thread-safe
    /// when background worker threads are active.
    ///
    /// English is the source language of the code, so it needs no translator: selecting it simply
    /// removes the installed one.
    class LanguageManager : public QObject
    {
        Q_OBJECT

    public:
        /// Returns the translator for a language, or nullptr when none is available.
        using TranslatorFactory = std::function<std::unique_ptr<QTranslator>(gf::settings::bo::AppLanguage)>;

        /// Default factory: loads `:/i18n/git_flux_<code>.qm` embedded by qt_add_translations.
        [[nodiscard]] static TranslatorFactory resourceTranslatorFactory();

        explicit LanguageManager(QQmlEngine* engine,
                                 TranslatorFactory factory = resourceTranslatorFactory(),
                                 QObject* parent = nullptr);
        ~LanguageManager() override;

        /// Italian for Italian system locales, English otherwise.
        [[nodiscard]] static gf::settings::bo::AppLanguage detectSystemLanguage(
            const QLocale& systemLocale = QLocale::system());

        [[nodiscard]] static QLocale localeFor(gf::settings::bo::AppLanguage language);

        [[nodiscard]] gf::settings::bo::AppLanguage currentLanguage() const noexcept { return m_current; }
        [[nodiscard]] QLocale currentLocale() const { return m_locale; }
        [[nodiscard]] bool hasTranslator() const noexcept { return m_translator != nullptr; }

        void apply(gf::settings::bo::AppLanguage language);

    private:
        void removeTranslator();

        QQmlEngine* m_engine;
        TranslatorFactory m_factory;
        std::unique_ptr<QTranslator> m_translator;
        gf::settings::bo::AppLanguage m_current = gf::settings::bo::kDefaultLanguage;
        QLocale m_locale = localeFor(gf::settings::bo::kDefaultLanguage);
        bool m_applied = false;
    };
} // namespace gf::desktop
