#include "desktop/i18n/language_manager.hpp"

#include <QCoreApplication>
#include <QQmlEngine>
#include <QString>
#include <QTranslator>
#include <QDebug>

namespace gf::desktop
{
    namespace bo = gf::settings::bo;

    LanguageManager::TranslatorFactory LanguageManager::resourceTranslatorFactory()
    {
        return [](const bo::AppLanguage language) -> std::unique_ptr<QTranslator>
        {
            const QString code = QString::fromUtf8(bo::toCode(language).data(),
                                                   static_cast<qsizetype>(bo::toCode(language).size()));
            auto translator = std::make_unique<QTranslator>();
            if (!translator->load(QStringLiteral(":/i18n/git_flux_%1.qm").arg(code)))
            {
                qWarning().noquote() << "No translation available for language" << code;
                return nullptr;
            }
            return translator;
        };
    }

    LanguageManager::LanguageManager(QQmlEngine* engine, TranslatorFactory factory, QObject* parent)
        : QObject(parent),
          m_engine(engine),
          m_factory(std::move(factory))
    {
    }

    LanguageManager::~LanguageManager()
    {
        removeTranslator();
    }

    bo::AppLanguage LanguageManager::detectSystemLanguage(const QLocale& systemLocale)
    {
        return systemLocale.language() == QLocale::Italian ? bo::AppLanguage::Italian : bo::AppLanguage::English;
    }

    QLocale LanguageManager::localeFor(const bo::AppLanguage language)
    {
        switch (language)
        {
        case bo::AppLanguage::English: return QLocale(QLocale::English, QLocale::UnitedStates);
        case bo::AppLanguage::Italian: return QLocale(QLocale::Italian, QLocale::Italy);
        }
        return QLocale(QLocale::English, QLocale::UnitedStates);
    }

    void LanguageManager::removeTranslator()
    {
        if (m_translator)
        {
            QCoreApplication::removeTranslator(m_translator.get());
            m_translator.reset();
        }
    }

    void LanguageManager::apply(const bo::AppLanguage language)
    {
        if (m_applied && language == m_current) return;

        removeTranslator();
        if (language != bo::AppLanguage::English && m_factory)
        {
            m_translator = m_factory(language);
            if (m_translator)
            {
                QCoreApplication::installTranslator(m_translator.get());
            }
        }

        m_current = language;
        m_locale = localeFor(language);
        m_applied = true;

        if (m_engine)
        {
            const auto code = bo::toCode(language);
            m_engine->setUiLanguage(QString::fromLatin1(code.data(), static_cast<qsizetype>(code.size())));
            m_engine->retranslate();
        }
    }
} // namespace gf::desktop
