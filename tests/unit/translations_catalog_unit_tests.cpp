#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

#include <filesystem>

namespace
{
    struct Message
    {
        QString context;
        QString source;
        QString translation;
        QString type; // value of translation@type ("" when finished)
    };

    std::filesystem::path catalogPath()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" /
               "translations" / "git_flux_it.ts";
    }

    QList<Message> loadCatalog()
    {
        QFile file(QString::fromStdString(catalogPath().string()));
        REQUIRE(file.open(QIODevice::ReadOnly));

        QList<Message> messages;
        QXmlStreamReader xml(&file);
        QString context;
        Message current;
        while (!xml.atEnd())
        {
            xml.readNext();
            if (!xml.isStartElement())
            {
                continue;
            }
            if (xml.name() == u"name")
            {
                context = xml.readElementText();
            }
            else if (xml.name() == u"message")
            {
                current = Message{context, {}, {}, {}};
            }
            else if (xml.name() == u"source")
            {
                current.source = xml.readElementText();
            }
            else if (xml.name() == u"translation")
            {
                current.type = xml.attributes().value(QStringLiteral("type")).toString();
                current.translation = xml.readElementText();
                messages.push_back(current);
            }
        }
        REQUIRE_FALSE(xml.hasError());
        return messages;
    }

    QStringList placeholders(const QString& text)
    {
        static const QRegularExpression re(QStringLiteral("%(\\d+|n)"));
        QStringList found;
        auto it = re.globalMatch(text);
        while (it.hasNext())
        {
            found << it.next().captured(0);
        }
        found.sort();
        return found;
    }
} // namespace

TEST_CASE("Italian catalog has no unfinished, vanished or empty translations", "[unit][i18n][catalog]")
{
    const auto messages = loadCatalog();
    REQUIRE(messages.size() > 800);

    for (const auto& m : messages)
    {
        INFO("[" << m.context.toStdString() << "] " << m.source.toStdString());
        CHECK(m.type.isEmpty());
        CHECK_FALSE(m.translation.isEmpty());
    }
}

TEST_CASE("Italian translations keep the same placeholders as the English source", "[unit][i18n][catalog]")
{
    for (const auto& m : loadCatalog())
    {
        INFO("[" << m.context.toStdString() << "] " << m.source.toStdString());
        CHECK(placeholders(m.source) == placeholders(m.translation));
    }
}

TEST_CASE("Italian catalog has no duplicate source within a context", "[unit][i18n][catalog]")
{
    QSet<QString> seen;
    for (const auto& m : loadCatalog())
    {
        const QString key = m.context + QLatin1Char('\x1f') + m.source;
        INFO("[" << m.context.toStdString() << "] " << m.source.toStdString());
        CHECK_FALSE(seen.contains(key));
        seen.insert(key);
    }
}
