#include "support/viewmodel_test_prelude.hpp"

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>

namespace
{
    std::filesystem::path desktopDir(const char* subdir)
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / subdir;
    }
} // namespace

// English is the source language: user-facing text goes through QCoreApplication::translate / tr, and Italian
// lives in git_flux_it.ts. A literal Italian text would show untranslated in the English UI.
TEST_CASE("View models and services: no hard-coded Italian user-facing strings", "[i18n]")
{
    // Words that only occur in Italian text (no English, code or Git term among them)
    const QRegularExpression italian(
        QStringLiteral(R"re(\b(in corso|alla|della|nella|sul|tuo|tua|aggiungila|inseriscilo|chiave|impronte|)re"
                       R"re(diagnostica|alternativa|usa|prova|negato|rifiutato|richiesto|passato|avvio|clonazione|)re"
                       R"re(avviato|creato|aggiornato|terminale|errore|impossibile|nessun|nessuna|cartella|binario|)re"
                       R"re(immagine|documento|archivio|pacchetto|pagine|titolo|autore|durata|dimensione|)re"
                       R"re(risoluzione|eseguibile|libreria|invariata|superiore|grafica|vettoriale|icona|)re"
                       R"re(tipografico|modulo|versione|struttura|formato|presentazione|compilato|stima)\b)re"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression literal(QStringLiteral(R"re(QStringLiteral\("([^"]*)"\))re"));

    QStringList offenders;
    for (const char* subdir : {"viewmodels", "services"})
    {
        QDirIterator it(QString::fromStdString(desktopDir(subdir).string()),
                        {QStringLiteral("*.cpp"), QStringLiteral("*.hpp")}, QDir::Files, QDirIterator::Subdirectories);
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
                    if (italian.match(text).hasMatch())
                    {
                        offenders << QStringLiteral("%1/%2:%3: %4")
                                         .arg(QLatin1String(subdir), QFileInfo(path).fileName())
                                         .arg(lineNumber)
                                         .arg(text);
                    }
                }
            }
        }
    }
    INFO(offenders.join(QLatin1Char('\n')).toStdString());
    CHECK(offenders.isEmpty());
}

TEST_CASE("QML views: no hard-coded Italian user-facing strings", "[i18n]")
{
    const QRegularExpression italian(
        QStringLiteral(R"re(\b(PRIMA|DOPO|VALORE|SOMMARIO DOCUMENTO|STASH SALVATI|URL API)\b)re"));
    const QRegularExpression propLiteral(
        QStringLiteral(R"re(\b(?:text|title|placeholderText|label)\s*:\s*"([^"]+)")re"));

    QStringList offenders;
    QDirIterator it(QString::fromStdString(desktopDir("ui/qml/views").string()),
                    {QStringLiteral("*.qml")}, QDir::Files, QDirIterator::Subdirectories);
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
            auto matches = propLiteral.globalMatch(line);
            while (matches.hasNext())
            {
                const QString text = matches.next().captured(1);
                if (italian.match(text).hasMatch())
                {
                    offenders << QStringLiteral("%1:%2: %3").arg(QFileInfo(path).fileName()).arg(lineNumber).arg(text);
                }
            }
        }
    }
    INFO(offenders.join(QLatin1Char('\n')).toStdString());
    CHECK(offenders.isEmpty());
}
