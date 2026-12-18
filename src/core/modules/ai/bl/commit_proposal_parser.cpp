#include "core/modules/ai/bl/commit_proposal_parser.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace gf::ai::bl
{
    namespace
    {
        std::string_view trim(std::string_view s)
        {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
            return s;
        }

        bool startsWithNoCase(const std::string_view s, const std::string_view prefix)
        {
            return s.size() >= prefix.size()
                && std::ranges::equal(s.substr(0, prefix.size()), prefix, [](const char a, const char b)
                   {
                       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                   });
        }

        std::string withoutThinking(std::string text)
        {
            for (;;)
            {
                const auto open = text.find("<think>");
                if (open == std::string::npos) break;
                const auto close = text.find("</think>", open);
                text.erase(open, close == std::string::npos ? std::string::npos : close + 8 - open);
            }
            return text;
        }
    } // namespace

    std::expected<bo::CommitProposal, bo::ProviderError> CommitProposalParser::parse(const std::string_view raw)
    {
        std::string text = withoutThinking(std::string(raw));
        std::erase(text, '\r');

        std::vector<std::string> lines;
        for (std::size_t start = 0; start <= text.size();)
        {
            const std::size_t end = std::min(text.find('\n', start), text.size());
            std::string line = text.substr(start, end - start);
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
            if (!trim(line).starts_with("```")) lines.push_back(std::move(line)); // code fences
            start = end + 1;
        }

        std::size_t first = 0;
        while (first < lines.size() && trim(lines[first]).empty()) ++first;
        if (first == lines.size())
        {
            return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::EmptyAnswer, .httpStatus = 0, .detail = {}});
        }

        std::string_view subject = trim(lines[first]);
        for (const std::string_view label : {"commit message:", "subject:", "title:"})
        {
            if (startsWithNoCase(subject, label)) subject = trim(subject.substr(label.size()));
        }
        // A label on its own line: the subject is the next line
        if (subject.empty())
        {
            ++first;
            while (first < lines.size() && trim(lines[first]).empty()) ++first;
            if (first == lines.size())
            {
                return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::EmptyAnswer, .httpStatus = 0, .detail = {}});
            }
            subject = trim(lines[first]);
        }
        while (subject.size() >= 2 && (subject.front() == '"' || subject.front() == '\'' || subject.front() == '`')
               && subject.back() == subject.front())
        {
            subject = trim(subject.substr(1, subject.size() - 2));
        }

        bo::CommitProposal proposal;
        proposal.subject = std::string(subject);
        // A placeholder copied from the instructions is no scope: "docs(scope): x" becomes "docs: x" (task 7.9)
        for (const std::string_view placeholder : {"(scope)", "(area)", "(module)", "(component)"})
        {
            const auto at = proposal.subject.find(placeholder);
            const auto colon = proposal.subject.find(':');
            if (at != std::string::npos && at > 0 && colon != std::string::npos && at + placeholder.size() <= colon
                && std::ranges::all_of(proposal.subject.substr(0, at), [](const char c) { return std::islower(static_cast<unsigned char>(c)) != 0; }))
            {
                proposal.subject.erase(at, placeholder.size());
                break;
            }
        }
        bool blank = true; // drop the blank lines between subject and body
        for (std::size_t i = first + 1; i < lines.size(); ++i)
        {
            const bool isBlank = trim(lines[i]).empty();
            if (isBlank && blank) continue;
            if (startsWithNoCase(trim(lines[i]), "body:") && proposal.body.empty())
            {
                const auto rest = trim(trim(lines[i]).substr(5));
                if (rest.empty()) continue;
                proposal.body += std::string(rest) + "\n";
                blank = false;
                continue;
            }
            proposal.body += lines[i] + "\n";
            blank = isBlank;
        }
        while (!proposal.body.empty() && std::isspace(static_cast<unsigned char>(proposal.body.back()))) proposal.body.pop_back();
        if (proposal.subject.empty())
        {
            return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::EmptyAnswer, .httpStatus = 0, .detail = {}});
        }
        return proposal;
    }
} // namespace gf::ai::bl
