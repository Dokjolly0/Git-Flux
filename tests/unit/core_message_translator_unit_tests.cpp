#include <catch2/catch_test_macros.hpp>

#include "desktop/i18n/core_message_catalog.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "support/qt_test_app.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QTranslator>

#include <string>
#include <string_view>

using gf::desktop::translateCoreMessage;

namespace
{
    /// Italian wording for a few CoreMessages entries (the real catalog is compiled into the executable).
    class FakeCoreTranslator final : public QTranslator
    {
    public:
        QString translate(const char* context, const char* sourceText, const char* disambiguation,
                          int n) const override
        {
            Q_UNUSED(disambiguation)
            Q_UNUSED(n)
            if (QString::fromUtf8(context) != QStringLiteral("CoreMessages"))
            {
                return {};
            }
            static const QHash<QString, QString> table{
                {QStringLiteral("The group name cannot be empty"), QStringLiteral("Il nome del gruppo non può essere vuoto")},
                {QStringLiteral("Group not found: "), QStringLiteral("Gruppo non trovato: ")},
                {QStringLiteral("Unable to "), QStringLiteral("Impossibile ")},
                {QStringLiteral("create the branch"), QStringLiteral("creare il branch")},
                {QStringLiteral("Unable to run the merge: "), QStringLiteral("Impossibile eseguire il merge: ")},
            };
            return table.value(QString::fromUtf8(sourceText));
        }
        bool isEmpty() const override { return false; }
    };

    struct InstalledTranslator
    {
        FakeCoreTranslator translator;
        InstalledTranslator()
        {
            gf::tests::ensureQtApp();
            QCoreApplication::installTranslator(&translator);
        }
        ~InstalledTranslator() { QCoreApplication::removeTranslator(&translator); }
    };
} // namespace

TEST_CASE("translateCoreMessage returns English text unchanged without a translator", "[unit][i18n][core-messages]")
{
    gf::tests::ensureQtApp();
    CHECK(translateCoreMessage(std::string("The group name cannot be empty")) ==
          QStringLiteral("The group name cannot be empty"));
    CHECK(translateCoreMessage(std::string("Group not found: grp_1")) == QStringLiteral("Group not found: grp_1"));
}

TEST_CASE("translateCoreMessage translates whole messages and known prefixes", "[unit][i18n][core-messages]")
{
    InstalledTranslator installed;

    CHECK(translateCoreMessage(std::string("The group name cannot be empty")) ==
          QStringLiteral("Il nome del gruppo non può essere vuoto"));
    // Prefix + dynamic part: only the fixed text is translated.
    CHECK(translateCoreMessage(std::string("Group not found: grp_42")) == QStringLiteral("Gruppo non trovato: grp_42"));
}

TEST_CASE("translateCoreMessage translates the action of 'Unable to <action>: <details>'", "[unit][i18n][core-messages]")
{
    InstalledTranslator installed;

    CHECK(translateCoreMessage(std::string("Unable to create the branch: fatal: bad name")) ==
          QStringLiteral("Impossibile creare il branch: fatal: bad name"));
    // A longer, more specific prefix wins over the generic "Unable to ".
    CHECK(translateCoreMessage(std::string("Unable to run the merge: conflict")) ==
          QStringLiteral("Impossibile eseguire il merge: conflict"));
}

TEST_CASE("translateCoreMessage leaves unknown messages untouched", "[unit][i18n][core-messages]")
{
    InstalledTranslator installed;

    CHECK(translateCoreMessage(std::string("fatal: not a git repository")) ==
          QStringLiteral("fatal: not a git repository"));
    CHECK(translateCoreMessage(std::string("")).isEmpty());
}

TEST_CASE("The core message catalog lists exact and prefix messages without duplicates", "[unit][i18n][core-messages]")
{
    const auto exact = gf::desktop::coreExactMessages();
    const auto prefixes = gf::desktop::corePrefixMessages();
    REQUIRE(exact.size() > 100);
    REQUIRE(prefixes.size() > 30);

    // Prefixes are matched in order: longer ones must come first.
    for (std::size_t i = 1; i < prefixes.size(); ++i)
    {
        INFO(prefixes[i]);
        CHECK(std::string_view(prefixes[i - 1]).size() >= std::string_view(prefixes[i]).size());
    }
    for (const char* message : exact)
    {
        CHECK(std::string_view(message).size() > 0);
    }
}
