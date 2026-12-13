#include "support/terminal_test_prelude.hpp"

#include <algorithm>
#include <string_view>

TEST_CASE("TerminalDockPanel: Single click on output without selecting text returns focus to prompt for Up/Down and Ctrl+V", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& window = fx.window;
    auto& panelObj = fx.panelObj;
    auto* outputEdit = fx.outputEdit;
    auto* cmdInput = fx.cmdInput;

    QMetaObject::invokeMethod(panelObj.get(), "focusInput");
    QCoreApplication::processEvents();
    REQUIRE(cmdInput->hasActiveFocus());

    // Single click in the middle/empty area of outputTextEdit
    const QPoint clickPt = centerInWindow(outputEdit, 0.5, 0.7);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, clickPt);
    QCoreApplication::processEvents();

    CHECK(outputEdit->property("selectedText").toString().isEmpty());
    CHECK(cmdInput->hasActiveFocus());
    CHECK_FALSE(outputEdit->hasActiveFocus());

    // Up/Down navigates command history
    QTest::keyClick(&window, Qt::Key_Up);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo second_cmd"));

    QTest::keyClick(&window, Qt::Key_Up);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo alpha_line beta_line gamma_line"));

    QTest::keyClick(&window, Qt::Key_Down);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo second_cmd"));

    QTest::keyClick(&window, Qt::Key_Down);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString().isEmpty());

    // Ctrl+V pastes into cmdInput
    QGuiApplication::clipboard()->setText(QStringLiteral("git status"));
    QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString() == QStringLiteral("git status"));
}

TEST_CASE("TerminalDockPanel: Drag selection keeps output focused for Ctrl+C, while Ctrl+V and Up/Down still jump to prompt", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& window = fx.window;
    auto* outputEdit = fx.outputEdit;
    auto* cmdInput = fx.cmdInput;

    const QPoint startPt = outputEdit->mapToScene(QPointF(8, 12)).toPoint();
    const QPoint endPt = outputEdit->mapToScene(QPointF(std::max<qreal>(320.0, outputEdit->width() - 10.0), 72)).toPoint();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, startPt);
    QTest::mouseMove(&window, endPt, 10);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, endPt);
    QCoreApplication::processEvents();

    const QString selected = outputEdit->property("selectedText").toString();
    REQUIRE_FALSE(selected.isEmpty());
    CHECK(outputEdit->hasActiveFocus());

    // Ctrl+C copies the selected output text
    QGuiApplication::clipboard()->setText(QStringLiteral("stale"));
    QTest::keyClick(&window, Qt::Key_C, Qt::ControlModifier);
    QCoreApplication::processEvents();
    const QString copiedText = QGuiApplication::clipboard()->text();
    QString normalizedSelected = selected;
    normalizedSelected.replace(QChar(0x2029), QLatin1Char('\n'));
    normalizedSelected.replace(QChar(0x00A0), QLatin1Char(' '));
    CHECK(copiedText == normalizedSelected);
    CHECK(copiedText.contains(QStringLiteral("alpha_line beta_line gamma_line")));
    CHECK(outputEdit->hasActiveFocus());

    // Shift+Up extends keyboard selection inside outputEdit rather than jumping to prompt
    QTest::keyClick(&window, Qt::Key_Up, Qt::ShiftModifier);
    QCoreApplication::processEvents();
    CHECK(outputEdit->hasActiveFocus());

    // Clicking inside the output without dragging clears selection and returns focus to prompt
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, startPt);
    QCoreApplication::processEvents();
    CHECK(outputEdit->property("selectedText").toString().isEmpty());
    CHECK(cmdInput->hasActiveFocus());

    // Double-clicking a word selects it and keeps focus on outputEdit
    QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, startPt);
    QCoreApplication::processEvents();
    CHECK_FALSE(outputEdit->property("selectedText").toString().isEmpty());
    CHECK(outputEdit->hasActiveFocus());

    // Select all via Ctrl+A (output keeps focus), then Up arrow jumps to prompt history
    outputEdit->forceActiveFocus();
    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_A, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE_FALSE(outputEdit->property("selectedText").toString().isEmpty());
    REQUIRE(outputEdit->hasActiveFocus());

    QTest::keyClick(&window, Qt::Key_Up);
    QCoreApplication::processEvents();
    CHECK(cmdInput->hasActiveFocus());
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo second_cmd"));

    // Focus output again with Ctrl+A, then Ctrl+V jumps to prompt and pastes
    cmdInput->setProperty("text", QString());
    outputEdit->forceActiveFocus();
    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_A, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE(outputEdit->hasActiveFocus());

    QGuiApplication::clipboard()->setText(QStringLiteral("git diff --stat"));
    QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    CHECK(cmdInput->hasActiveFocus());
    CHECK(cmdInput->property("text").toString() == QStringLiteral("git diff --stat"));
}

TEST_CASE("TerminalDockPanel: While a command is running, prompt highlights stdin mode and disables Up/Down history", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* panelItem = fx.panelItem;
    auto* outputEdit = fx.outputEdit;
    auto* cmdInput = fx.cmdInput;

    auto* promptBar = panelItem->findChild<QQuickItem*>(QStringLiteral("promptBar"));
    auto* promptTopBorder = panelItem->findChild<QQuickItem*>(QStringLiteral("promptTopBorder"));
    REQUIRE(promptBar != nullptr);
    REQUIRE(promptTopBorder != nullptr);
    CHECK_FALSE(promptBar->property("isStdinMode").toBool());
    CHECK(promptTopBorder->property("height").toInt() == 1);

    // Start a command that waits for one line on stdin
#ifdef _WIN32
    // The default Windows shell is PowerShell when installed: run this cmd syntax in cmd explicitly.
    // cmd expands %line% when it reads the line, before set /p assigns it: `call` expands it again afterwards.
    vm.setActiveTabShell(QStringLiteral("cmd"));
    vm.executeCommand(QStringLiteral("set /p line= && call echo GOT:%line%"));
#else
    vm.executeCommand(QStringLiteral("read line && echo \"GOT:$line\""));
#endif
    REQUIRE(QTest::qWaitFor([&]() { return vm.isRunning(); }, 3000));
    QCoreApplication::processEvents();

    CHECK(promptBar->property("isStdinMode").toBool());
    CHECK(promptTopBorder->property("height").toInt() == 2);

    // Pressing Up/Down on cmdInput must NOT inject old shell commands while running
    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_Up);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString().isEmpty());

    QTest::keyClick(&window, Qt::Key_Down);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString().isEmpty());

    // Interactive stdin input still works and completes the waiting command
    QGuiApplication::clipboard()->setText(QStringLiteral("hello_stdin"));
    QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_Return);
    REQUIRE(vm.waitForIdle(5000));
    QCoreApplication::processEvents();

    CHECK_FALSE(vm.isRunning());
    CHECK_FALSE(promptBar->property("isStdinMode").toBool());
    CHECK(promptTopBorder->property("height").toInt() == 1);
    CHECK(outputEdit->property("text").toString().contains(QStringLiteral("GOT:hello_stdin")));

    // Once finished, Up navigates command history again
    QTest::keyClick(&window, Qt::Key_Up);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString().contains(QStringLiteral("echo")));
}

#ifndef _WIN32
TEST_CASE("TerminalDockPanel: PTY no-echo prompt switches prompt bar into masked password mode without leaking the secret", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* panelItem = fx.panelItem;
    auto* outputEdit = fx.outputEdit;
    auto* cmdInput = fx.cmdInput;

    auto* promptBar = panelItem->findChild<QQuickItem*>(QStringLiteral("promptBar"));
    auto* stdinPillText = panelItem->findChild<QQuickItem*>(QStringLiteral("stdinPillText"));
    REQUIRE(promptBar != nullptr);
    REQUIRE(stdinPillText != nullptr);

    vm.executeCommand(QStringLiteral(
        "stty -echo </dev/tty && printf '[sudo] Password: ' >/dev/tty && IFS= read -r pw </dev/tty && stty echo </dev/tty && printf '\\nAUTH_LEN=%d\\n' \"${#pw}\""));
    REQUIRE(QTest::qWaitFor([&]() { return vm.isPasswordPrompt(); }, 3000));
    QCoreApplication::processEvents();

    CHECK(promptBar->property("isPasswordMode").toBool());
    CHECK(cmdInput->property("echoMode").toInt() == 2); // TextInput.Password
    CHECK(stdinPillText->property("text").toString().contains(QStringLiteral("password"), Qt::CaseInsensitive));
    CHECK(outputEdit->property("text").toString().contains(QStringLiteral("[sudo] Password:")));

    // Typing a secret must not persist it into the tab draft
    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();
    QGuiApplication::clipboard()->setText(QStringLiteral("top_secret_42"));
    QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    CHECK(vm.activeInputDraft().isEmpty());

    QTest::keyClick(&window, Qt::Key_Return);
    REQUIRE(vm.waitForIdle(5000));
    QCoreApplication::processEvents();

    CHECK_FALSE(vm.isRunning());
    CHECK_FALSE(vm.isPasswordPrompt());
    CHECK_FALSE(promptBar->property("isPasswordMode").toBool());
    CHECK(cmdInput->property("echoMode").toInt() == 0); // TextInput.Normal
    CHECK(outputEdit->property("text").toString().contains(QStringLiteral("AUTH_LEN=13")));
    CHECK_FALSE(outputEdit->property("text").toString().contains(QStringLiteral("top_secret_42")));
}
#endif

TEST_CASE("TerminalDockPanel: History autosuggestions appear as ghost text and accept on Right Arrow", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* cmdInput = fx.cmdInput;

    // Fixture history contains:
    //   [0] "echo alpha_line beta_line gamma_line"
    //   [1] "echo second_cmd"
    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();

    // Typing "echo " matches the most recent command ("echo second_cmd")
    QGuiApplication::clipboard()->setText(QStringLiteral("echo "));
    QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    CHECK(vm.ghostText() == QStringLiteral("second_cmd"));

    // Narrowing to "echo alpha" matches the earlier command
    cmdInput->setProperty("text", QStringLiteral("echo alpha"));
    cmdInput->setProperty("cursorPosition", 10);
    vm.updateCompletions(QStringLiteral("echo alpha"), 10, false);
    QCoreApplication::processEvents();
    CHECK(vm.ghostText() == QStringLiteral("_line beta_line gamma_line"));

    // Pressing Right Arrow at the end of input accepts the full history command
    QTest::keyClick(&window, Qt::Key_Right);
    QCoreApplication::processEvents();
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo alpha_line beta_line gamma_line"));
    CHECK(vm.ghostText().isEmpty());
}


TEST_CASE("TerminalDockPanel: Ctrl+R searches the command history and inserts the chosen command without running it",
          "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* cmdInput = fx.cmdInput;
    auto* popup = fx.panelItem->findChild<QQuickItem*>(QStringLiteral("terminalHistorySearchPopup"));
    auto* searchField = fx.panelItem->findChild<QQuickItem*>(QStringLiteral("historySearchField"));
    REQUIRE(popup != nullptr);
    REQUIRE(searchField != nullptr);

    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();
    const QString outputBefore = fx.outputEdit->property("text").toString();

    // Ctrl+R opens the search with every command, newest first
    QTest::keyClick(&window, Qt::Key_R, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE(popup->isVisible());
    CHECK(searchField->hasActiveFocus());
    REQUIRE(popup->property("results").toList().size() == 2);
    CHECK(popup->property("results").toList().front().toMap().value(QStringLiteral("command")).toString()
          == QStringLiteral("echo second_cmd"));

    // Typing narrows the matches
    for (const char c : std::string_view("alpha"))
    {
        QTest::keyClick(&window, c);
    }
    REQUIRE(QTest::qWaitFor([&]() { return popup->property("results").toList().size() == 1; }, 2000));

    // Enter puts the command in the prompt, closes the search and runs nothing
    QTest::keyClick(&window, Qt::Key_Return);
    QCoreApplication::processEvents();
    CHECK_FALSE(popup->isVisible());
    CHECK(cmdInput->hasActiveFocus());
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo alpha_line beta_line gamma_line"));
    CHECK(vm.activeInputDraft() == QStringLiteral("echo alpha_line beta_line gamma_line"));
    CHECK_FALSE(vm.isRunning());
    CHECK(fx.outputEdit->property("text").toString() == outputBefore);

    // Escape closes the search and leaves the prompt as it was
    QTest::keyClick(&window, Qt::Key_R, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE(popup->isVisible());
    QTest::keyClick(&window, Qt::Key_Escape);
    QCoreApplication::processEvents();
    CHECK_FALSE(popup->isVisible());
    CHECK(cmdInput->hasActiveFocus());
    CHECK(cmdInput->property("text").toString() == QStringLiteral("echo alpha_line beta_line gamma_line"));
}

TEST_CASE("TerminalDockPanel: Multi-line commands keep their lines in the prompt, the history and the output",
          "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* cmdInput = fx.cmdInput;
    auto* promptBar = fx.panelItem->findChild<QQuickItem*>(QStringLiteral("promptBar"));
    REQUIRE(promptBar != nullptr);
    const qreal singleLineHeight = promptBar->height();

    const auto setInput = [&](const QString& text)
    {
        cmdInput->setProperty("text", text);
        cmdInput->setProperty("cursorPosition", static_cast<int>(text.size()));
        QCoreApplication::processEvents();
    };
    const auto type = [&](std::string_view chars)
    {
        for (const char c : chars) QTest::keyClick(&window, c);
        QCoreApplication::processEvents();
    };

    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();

    // The two sections that run a continued command check how a POSIX shell joins the lines; cmd and PowerShell
    // continue with other characters (CommandLineTokenizer's own tests cover them)
#ifndef _WIN32
    SECTION("A pasted multi-line command keeps its line breaks and the prompt grows to show them")
    {
        QGuiApplication::clipboard()->setText(QStringLiteral("echo one \\\r\n  two \\\r\n  three"));
        QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString().count(QLatin1Char('\n')) == 2);
        REQUIRE(QTest::qWaitFor([&]() { return promptBar->height() > singleLineHeight * 1.5; }, 2000));

        QTest::keyClick(&window, Qt::Key_Return);
        REQUIRE(vm.waitForIdle(5000));
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString().isEmpty());
        // Run as one command (the shell joined the continued lines), saved with its lines, CRLF normalized
        CHECK(vm.copyActiveOutput().contains(QStringLiteral("one two three")));
        CHECK(vm.historyPrevious(QString()) == QStringLiteral("echo one \\\n  two \\\n  three"));
        // The output header shows the continuation lines on their own rows
        const QString outputHtml = fx.outputEdit->property("text").toString();
        CHECK(outputHtml.contains(QStringLiteral("&gt;")));
        REQUIRE(QTest::qWaitFor([&]() { return promptBar->height() == singleLineHeight; }, 2000));

        // Ctrl+R lists it on one row, its line breaks shown as a dimmed "\\n"
        auto* popup = fx.panelItem->findChild<QQuickItem*>(QStringLiteral("terminalHistorySearchPopup"));
        REQUIRE(popup != nullptr);
        QVariant row;
        QMetaObject::invokeMethod(popup, "highlighted", Q_RETURN_ARG(QVariant, row),
                                  Q_ARG(QVariant, QStringLiteral("echo one \\\n  two")));
        CHECK(row.toString().startsWith(QStringLiteral("echo one \\<span")));
        CHECK(row.toString().contains(QStringLiteral("> \\n </span>  two")));
        CHECK_FALSE(row.toString().contains(QLatin1Char('\n')));
    }

#endif

    SECTION("Shift+Enter starts a new line; Up moves inside the command before reaching the history")
    {
        type("echo a");
        QTest::keyClick(&window, Qt::Key_Return, Qt::ShiftModifier);
        type("echo b");
        CHECK(cmdInput->property("text").toString() == QStringLiteral("echo a\necho b"));
        CHECK_FALSE(vm.isRunning());

        // Up from the second line moves to the first, leaving the command alone
        QTest::keyClick(&window, Qt::Key_Up);
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString() == QStringLiteral("echo a\necho b"));
        CHECK(cmdInput->property("cursorPosition").toInt() <= 6);

        // From the first line, Up browses the history
        QTest::keyClick(&window, Qt::Key_Up);
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString() == QStringLiteral("echo second_cmd"));
    }

#ifndef _WIN32
    SECTION("Enter on an unfinished command starts a new line; Ctrl+Enter runs it anyway")
    {
        setInput(QStringLiteral("echo joined \\"));
        QTest::keyClick(&window, Qt::Key_Return);
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString() == QStringLiteral("echo joined \\\n"));
        CHECK_FALSE(vm.isRunning());

        type("lines");
        QTest::keyClick(&window, Qt::Key_Return);
        REQUIRE(vm.waitForIdle(5000));
        CHECK(vm.copyActiveOutput().contains(QStringLiteral("joined lines")));

        setInput(QStringLiteral("echo forced &&"));
        QTest::keyClick(&window, Qt::Key_Return, Qt::ControlModifier);
        REQUIRE(vm.waitForIdle(5000));
        QCoreApplication::processEvents();
        CHECK(cmdInput->property("text").toString().isEmpty());
        CHECK(vm.copyActiveOutput().contains(QStringLiteral("echo forced &&")));
    }
#endif
}
