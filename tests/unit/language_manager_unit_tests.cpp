#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/i18n/language_manager.hpp"
#include "support/qt_test_app.hpp"

#include <QCoreApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QTranslator>

using gf::desktop::AppBootstrap;
using gf::desktop::LanguageManager;
using gf::settings::bo::AppLanguage;

namespace
{
    /// Translator that needs no .qm file: translates one known source string.
    class FakeItalianTranslator final : public QTranslator
    {
    public:
        QString translate(const char* context, const char* sourceText, const char* disambiguation,
                          int n) const override
        {
            Q_UNUSED(context)
            Q_UNUSED(disambiguation)
            Q_UNUSED(n)
            return QString::fromUtf8(sourceText) == QStringLiteral("Open") ? QStringLiteral("Apri") : QString();
        }
        bool isEmpty() const override { return false; }
    };

    LanguageManager::TranslatorFactory fakeFactory(int* callCount = nullptr)
    {
        return [callCount](const AppLanguage language) -> std::unique_ptr<QTranslator>
        {
            if (callCount) ++*callCount;
            if (language == AppLanguage::Italian) return std::make_unique<FakeItalianTranslator>();
            return nullptr;
        };
    }

    QString translated() { return QCoreApplication::translate("Test", "Open"); }

    struct LocaleGuard
    {
        QLocale previous = QLocale();
        ~LocaleGuard() { QLocale::setDefault(previous); }
    };
} // namespace

TEST_CASE("LanguageManager detects Italian system locales and falls back to English", "[unit][i18n]")
{
    CHECK(LanguageManager::detectSystemLanguage(QLocale(QLocale::Italian, QLocale::Italy)) == AppLanguage::Italian);
    CHECK(LanguageManager::detectSystemLanguage(QLocale(QLocale::Italian, QLocale::Switzerland)) ==
          AppLanguage::Italian);
    CHECK(LanguageManager::detectSystemLanguage(QLocale(QLocale::English, QLocale::UnitedStates)) ==
          AppLanguage::English);
    CHECK(LanguageManager::detectSystemLanguage(QLocale(QLocale::French, QLocale::France)) ==
          AppLanguage::English);
}

TEST_CASE("LanguageManager installs and removes the translator without mutating global QLocale", "[unit][i18n]")
{
    gf::tests::ensureQtApp();
    const QLocale initialDefaultLocale = QLocale();
    QQmlEngine engine;
    LanguageManager manager(&engine, fakeFactory());

    CHECK(translated() == QStringLiteral("Open"));

    manager.apply(AppLanguage::Italian);
    CHECK(manager.currentLanguage() == AppLanguage::Italian);
    CHECK(manager.currentLocale().language() == QLocale::Italian);
    CHECK(manager.hasTranslator());
    CHECK(translated() == QStringLiteral("Apri"));
    // A-26: never call QLocale::setDefault() at runtime while worker threads may be active
    CHECK(QLocale() == initialDefaultLocale);

    manager.apply(AppLanguage::English);
    CHECK(manager.currentLanguage() == AppLanguage::English);
    CHECK(manager.currentLocale().language() == QLocale::English);
    CHECK_FALSE(manager.hasTranslator());
    CHECK(translated() == QStringLiteral("Open"));
    CHECK(QLocale() == initialDefaultLocale);
}

TEST_CASE("LanguageManager applies a language only once and applies English at first use", "[unit][i18n]")
{
    gf::tests::ensureQtApp();
    LocaleGuard guard;
    int calls = 0;
    LanguageManager manager(nullptr, fakeFactory(&calls));

    manager.apply(AppLanguage::Italian);
    manager.apply(AppLanguage::Italian);
    CHECK(calls == 1);

    manager.apply(AppLanguage::English);
    CHECK(calls == 1); // English never asks for a translator
    CHECK(translated() == QStringLiteral("Open"));
}

TEST_CASE("LanguageManager keeps the source text when no translator is available", "[unit][i18n]")
{
    gf::tests::ensureQtApp();
    LocaleGuard guard;
    LanguageManager manager(nullptr, [](AppLanguage) -> std::unique_ptr<QTranslator> { return nullptr; });

    manager.apply(AppLanguage::Italian);

    CHECK(manager.currentLanguage() == AppLanguage::Italian);
    CHECK_FALSE(manager.hasTranslator());
    CHECK(translated() == QStringLiteral("Open"));
}

TEST_CASE("LanguageManager removes its translator on destruction", "[unit][i18n]")
{
    gf::tests::ensureQtApp();
    LocaleGuard guard;
    {
        LanguageManager manager(nullptr, fakeFactory());
        manager.apply(AppLanguage::Italian);
        REQUIRE(translated() == QStringLiteral("Apri"));
    }
    CHECK(translated() == QStringLiteral("Open"));
}

TEST_CASE("AppBootstrap applies the stored language and follows settings changes", "[unit][i18n][settings]")
{
    gf::tests::ensureQtApp();
    LocaleGuard guard;
    AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    auto* manager = bootstrap.languageManager();
    REQUIRE(manager != nullptr);
    CHECK(manager->currentLanguage() == AppLanguage::English);

    bootstrap.settingsViewModel().setLanguage(QStringLiteral("it"));
    CHECK(manager->currentLanguage() == AppLanguage::Italian);
    CHECK(manager->currentLocale().language() == QLocale::Italian);

    bootstrap.settingsViewModel().setLanguage(QStringLiteral("en"));
    CHECK(manager->currentLanguage() == AppLanguage::English);
    CHECK(manager->currentLocale().language() == QLocale::English);
}
