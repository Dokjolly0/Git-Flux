#include "support/viewmodel_test_prelude.hpp"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMetaMethod>
#include <QRegularExpression>

#include <map>
#include <set>

namespace
{
    std::filesystem::path qmlRootDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml";
    }

    /// Names of the methods QML can call on instances of `meta` (slots, signals and Q_INVOKABLEs).
    std::set<QString> qmlCallableMethods(const QMetaObject& meta)
    {
        std::set<QString> names;
        for (int i = 0; i < meta.methodCount(); ++i)
        {
            const QMetaMethod method = meta.method(i);
            if (method.access() == QMetaMethod::Public)
            {
                names.insert(QString::fromLatin1(method.name()));
            }
        }
        return names;
    }
} // namespace

TEST_CASE (
"Every ViewModel method called from QML is invokable"
,
"[qml][ui][api]"
)
 {
    // QML identifiers that always refer to these ViewModels (properties named so across the views).
    // A plain C++ setter (no Q_INVOKABLE / slot) called as `diffViewer.setX(...)` throws a JS
    // TypeError at click time and the control silently does nothing.
    const std::map<QString, const QMetaObject*> receivers{
        {QStringLiteral("diffViewer"), &DiffViewModel::staticMetaObject},
        {QStringLiteral("branchManager"), &BranchManagerViewModel::staticMetaObject},
        {QStringLiteral("sessionVm"), &WorkspaceSessionViewModel::staticMetaObject},
        {QStringLiteral("workspaceSessionVm"), &WorkspaceSessionViewModel::staticMetaObject},
        {QStringLiteral("workingTree"), &WorkingTreeViewModel::staticMetaObject},
        {QStringLiteral("stashManager"), &StashManagerViewModel::staticMetaObject},
        {QStringLiteral("conflictResolver"), &ConflictResolverViewModel::staticMetaObject},
        {QStringLiteral("homeHubVm"), &HomeHubViewModel::staticMetaObject},
    };

    std::map<QString, std::set<QString>> callable;
    for (const auto& [identifier, meta] : receivers)
    {
        callable[identifier] = qmlCallableMethods(*meta);
    }

    const QRegularExpression callPattern(QStringLiteral(R"(\b(diffViewer|branchManager|sessionVm|workspaceSessionVm|workingTree|stashManager|conflictResolver|homeHubVm)\.(\w+)\s*\()"));
    int checkedCalls = 0;

    QDirIterator it(QString::fromStdString(qmlRootDir().string()), {QStringLiteral("*.qml")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));

        for (int lineNo = 0; lineNo < lines.size(); ++lineNo)
        {
            auto matches = callPattern.globalMatch(lines.at(lineNo));
            while (matches.hasNext())
            {
                const auto match = matches.next();
                const QString identifier = match.captured(1);
                const QString method = match.captured(2);
                ++checkedCalls;

                INFO(QFileInfo(path).fileName().toStdString() << ":" << (lineNo + 1) << " calls "
                     << identifier.toStdString() << "." << method.toStdString() << "()");
                CHECK(callable.at(identifier).contains(method));
            }
        }
    }

    // Guard against the scan silently finding nothing (e.g. a moved QML directory)
    CHECK(checkedCalls > 20);
}
