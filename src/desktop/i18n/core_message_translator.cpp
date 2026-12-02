#include "desktop/i18n/core_message_translator.hpp"

#include "desktop/i18n/core_message_catalog.hpp"

#include <QCoreApplication>

#include <string_view>

namespace gf::desktop
{
    namespace
    {
        constexpr const char* kContext = "CoreMessages";
        constexpr std::string_view kUnablePrefix = "Unable to ";

        [[nodiscard]] QString lookup(const std::string& source)
        {
            return QCoreApplication::translate(kContext, source.c_str());
        }
    } // namespace

    QString translateCoreMessage(const std::string_view message)
    {
        const std::string source(message);
        const QString original = QString::fromUtf8(source.data(), static_cast<qsizetype>(source.size()));

        // 1. Whole message.
        if (const QString exact = lookup(source); exact != original)
        {
            return exact;
        }

        // 2. Longest known prefix followed by a dynamic part (the list is ordered by length).
        for (const char* prefixText : corePrefixMessages())
        {
            const std::string_view prefix(prefixText);
            if (message.size() <= prefix.size() || message.substr(0, prefix.size()) != prefix)
            {
                continue;
            }

            const std::string head(prefix);
            std::string rest(message.substr(prefix.size()));
            const QString translatedHead = lookup(head);

            // "Unable to <action>: <details>": the action is a separately translated phrase.
            if (prefix == kUnablePrefix)
            {
                if (const auto colon = rest.find(": "); colon != std::string::npos)
                {
                    const std::string action = rest.substr(0, colon);
                    return translatedHead + lookup(action) +
                           QString::fromUtf8(rest.data() + colon, static_cast<qsizetype>(rest.size() - colon));
                }
            }
            return translatedHead + QString::fromUtf8(rest.data(), static_cast<qsizetype>(rest.size()));
        }

        return original;
    }

    QString translateCoreMessage(const std::string& message)
    {
        return translateCoreMessage(std::string_view(message));
    }
} // namespace gf::desktop
