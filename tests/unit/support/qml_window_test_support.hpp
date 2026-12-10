#pragma once

// Helpers for tests that drive the real main window (main.qml) on a temporary git repository.

#include <catch2/catch_test_macros.hpp>

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QQuickItem>
#include <QStringList>
#include <QTest>

#include <filesystem>
#include <functional>

namespace gf::tests
{
    inline std::filesystem::path mainQmlPath()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "main.qml";
    }

    inline void runGit(const QString& repo, const QStringList& args)
    {
        QProcess p;
        p.setWorkingDirectory(repo);
        p.start(QStringLiteral("git"), args);
        REQUIRE(p.waitForFinished(30000));
        INFO("git " << args.join(' ').toStdString() << ": " << p.readAllStandardError().toStdString());
        REQUIRE(p.exitCode() == 0);
    }

    inline void writeTextFile(const QString& path, const QString& text)
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(text.toUtf8());
    }

    inline bool waitUntil(const std::function<bool()>& condition, const int timeoutMs = 10000)
    {
        QElapsedTimer timer;
        timer.start();
        while (!condition())
        {
            if (timer.elapsed() > timeoutMs) return false;
            QTest::qWait(20);
        }
        return true;
    }

    /// First item (depth first) whose QML type name starts with `prefix` (e.g. "CommitHistoryPanel").
    inline QQuickItem* findItemByType(QQuickItem* root, const char* prefix)
    {
        if (QString::fromLatin1(root->metaObject()->className()).startsWith(QLatin1String(prefix))) return root;
        for (auto* child : root->childItems())
        {
            if (auto* found = findItemByType(child, prefix)) return found;
        }
        return nullptr;
    }

    /// First item of the visual tree with this objectName (QObject::findChild misses reparented items).
    inline QQuickItem* findItemByName(QQuickItem* root, const QString& objectName)
    {
        if (root->objectName() == objectName) return root;
        for (auto* child : root->childItems())
        {
            if (auto* found = findItemByName(child, objectName)) return found;
        }
        return nullptr;
    }
} // namespace gf::tests
