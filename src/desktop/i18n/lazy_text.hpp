#pragma once

#include <QString>

#include <concepts>
#include <functional>
#include <utility>

namespace gf::desktop
{
    /// A message that is translated each time it is read.
    ///
    /// A ViewModel keeps a status or error as the way to write it, not as the text: when the user changes
    /// language, re-emitting the property's NOTIFY signal is enough to show the message in the new language.
    /// The function runs on the GUI thread, so it may call tr() and the core message catalog.
    class LazyText
    {
    public:
        LazyText() = default;

        template <typename Make>
            requires std::invocable<const Make&> && std::convertible_to<std::invoke_result_t<const Make&>, QString>
        LazyText(Make make) : m_make(std::move(make)) // NOLINT(google-explicit-constructor): assigned from lambdas
        {
        }

        [[nodiscard]] QString text() const { return m_make ? QString(m_make()) : QString(); }
        [[nodiscard]] bool isEmpty() const noexcept { return !m_make; }
        void clear() noexcept { m_make = nullptr; }

    private:
        std::function<QString()> m_make;
    };
} // namespace gf::desktop
