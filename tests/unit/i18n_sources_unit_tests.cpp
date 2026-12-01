#include "support/viewmodel_test_prelude.hpp"

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>

namespace
{
    std::filesystem::path viewModelsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "viewmodels";
    }
} // namespace

// English is the source language: user-facing text goes through QCoreApplication::translate / tr, and Italian
// lives in git_flux_it.ts. A literal Italian sentence would show untranslated in the English UI.
TEST_CASE("ViewModels: no hard-coded Italian user-facing strings", "[i18n]")
{
    // Words that only occur in Italian sentences (no English, code or Git term among them)
    const QRegularExpression italian(
        QStringLiteral(R"re(\b(in corso|alla|della|nella|sul|tuo|tua|aggiungila|inseriscilo|chiave|impronte|)re"
                       R"re(diagnostica|alternativa|usa|prova|negato|rifiutato|richiesto|passato|avvio|clonazione|)re"
                       R"re(avviato|creato|aggiornato|terminale|errore|impossibile|nessun|nessuna|cartella)\b)re"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression literal(QStringLiteral(R"re(QStringLiteral\("([^"]*)"\))re"));

    QStringList offenders;
    QDirIterator it(QString::fromStdString(viewModelsDir().string()), {QStringLiteral("*.cpp"), QStringLiteral("*.hpp")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        int lineNumber = 0;
        while (!file.atEnd())
        {
            const QString line = QString::fromUtf8(file.readLine());
            ++lineNumber;
            auto matches = literal.globalMatch(line);
            while (matches.hasNext())
            {
                const QString text = matches.next().captured(1);
                if (text.contains(QLatin1Char(' ')) && italian.match(text).hasMatch())
                {
                    offenders << QStringLiteral("%1:%2: %3").arg(QFileInfo(path).fileName()).arg(lineNumber).arg(text);
                }
            }
        }
    }
    INFO(offenders.join(QLatin1Char('\n')).toStdString());
    CHECK(offenders.isEmpty());
}
