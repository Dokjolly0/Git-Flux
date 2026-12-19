#include "core/modules/ai/bl/commit_style_service.hpp"

#include "core/modules/ai/bl/evidence_path_policy.hpp"

#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace gf::ai::bl
{
    namespace
    {
        struct Conventional
        {
            std::string type;
            std::string scope; // without parentheses, empty when absent
        };

        /// "type: text", "type(scope): text", with an optional "!" before the colon.
        [[nodiscard]] std::optional<Conventional> parseConventional(const std::string_view subject)
        {
            std::size_t i = 0;
            while (i < subject.size() && subject[i] >= 'a' && subject[i] <= 'z') ++i;
            if (i == 0) return std::nullopt;
            Conventional result{.type = std::string(subject.substr(0, i)), .scope = {}};
            if (i < subject.size() && subject[i] == '(')
            {
                const std::size_t close = subject.find_first_of("()", i + 1);
                if (close == std::string_view::npos || subject[close] != ')' || close == i + 1) return std::nullopt;
                result.scope = std::string(subject.substr(i + 1, close - i - 1));
                i = close + 1;
            }
            if (i < subject.size() && subject[i] == '!') ++i;
            if (subject.substr(i, 2) != ": " || subject.size() <= i + 2) return std::nullopt;
            return result;
        }

        /// An issue or ticket id used as scope ("#12", "ABC-123") is not a convention to repeat.
        [[nodiscard]] bool looksLikeReference(const std::string_view scope)
        {
            if (scope.starts_with('#')) return true;
            const std::size_t dash = scope.find('-');
            if (dash == std::string_view::npos || dash == 0 || dash + 1 >= scope.size()) return false;
            const auto upper = std::ranges::all_of(scope.substr(0, dash), [](const char c)
            {
                return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
            });
            const auto digits = std::ranges::all_of(scope.substr(dash + 1), [](const char c) { return c >= '0' && c <= '9'; });
            return upper && digits;
        }

        struct PathSets
        {
            std::set<std::string> files;
            std::set<std::string> folders;
            std::set<std::string> tops;
        };

        [[nodiscard]] PathSets pathSets(const std::vector<std::string>& paths)
        {
            PathSets sets;
            for (const auto& path : paths)
            {
                sets.files.insert(path);
                const std::size_t slash = path.rfind('/');
                if (slash == std::string::npos) continue;
                const std::string folder = path.substr(0, slash);
                sets.tops.insert(folder.substr(0, folder.find('/')));
                sets.folders.insert(folder);
            }
            return sets;
        }

        [[nodiscard]] bool intersects(const std::set<std::string>& a, const std::set<std::string>& b)
        {
            return std::ranges::any_of(a, [&b](const std::string& item) { return b.contains(item); });
        }

        /// Highest vote; on a tie the label that got its first vote earliest (the most recent commit).
        [[nodiscard]] std::string winner(const std::vector<std::pair<std::string, std::size_t>>& votes)
        {
            const std::pair<std::string, std::size_t>* best = nullptr;
            for (const auto& entry : votes)
            {
                if (!best || entry.second > best->second) best = &entry;
            }
            return best ? best->first : std::string();
        }

        void vote(std::vector<std::pair<std::string, std::size_t>>& votes, const std::string& label, const std::size_t weight)
        {
            const auto it = std::ranges::find_if(votes, [&label](const auto& v) { return v.first == label; });
            if (it == votes.end()) votes.emplace_back(label, weight);
            else it->second += weight;
        }

        [[nodiscard]] std::size_t characters(const std::string_view text) noexcept
        {
            std::size_t n = 0;
            for (const char ch : text) n += (static_cast<unsigned char>(ch) & 0xC0U) != 0x80U;
            return n;
        }

        /// "it", "en" or "" from frequent function words of the subjects.
        [[nodiscard]] std::string language(const std::vector<StyleSample>& window)
        {
            static const std::set<std::string, std::less<>> kItalian{
                "il", "lo", "la", "gli", "le", "di", "del", "della", "che", "per", "con", "non", "una", "nel", "alla", "sono"};
            static const std::set<std::string, std::less<>> kEnglish{
                "the", "and", "of", "to", "for", "with", "when", "not", "from", "that", "this", "in", "on"};
            std::size_t italian = 0;
            std::size_t english = 0;
            for (const auto& sample : window)
            {
                std::string word;
                const auto flush = [&]
                {
                    if (kItalian.contains(word)) ++italian;
                    if (kEnglish.contains(word)) ++english;
                    word.clear();
                };
                for (const char c : sample.subject)
                {
                    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) word.push_back(static_cast<char>(c | 0x20));
                    else flush();
                }
                flush();
            }
            if (italian + english < 3) return {};
            return italian > english ? "it" : "en";
        }
    } // namespace

    CommitStyleService::CommitStyleService(git::ports::IGitCommandExecutor& git) noexcept
        : git_(git)
    {
    }

    std::vector<StyleSample> CommitStyleService::parseLog(const std::string_view output)
    {
        std::vector<StyleSample> samples;
        std::size_t start = output.find('\x1e');
        while (start != std::string_view::npos)
        {
            const std::size_t next = output.find('\x1e', start + 1);
            const std::string_view record = output.substr(start + 1, next == std::string_view::npos ? next : next - start - 1);
            start = next;

            const std::size_t f1 = record.find('\x1f');
            const std::size_t f2 = f1 == std::string_view::npos ? f1 : record.find('\x1f', f1 + 1);
            const std::size_t f3 = f2 == std::string_view::npos ? f2 : record.find('\x1f', f2 + 1);
            if (f3 == std::string_view::npos) continue;

            StyleSample sample;
            sample.subject = std::string(record.substr(f1 + 1, f2 - f1 - 1));
            sample.hasBody = !core::trim(record.substr(f2 + 1, f3 - f2 - 1)).empty();
            std::string_view rest = record.substr(f3 + 1);
            while (!rest.empty())
            {
                const std::size_t nul = rest.find('\0');
                const std::string_view path = core::trim(rest.substr(0, nul));
                if (!path.empty()) sample.paths.emplace_back(path);
                if (nul == std::string_view::npos) break;
                rest.remove_prefix(nul + 1);
            }
            samples.push_back(std::move(sample));
        }
        return samples;
    }

    bo::CommitStyleProfile CommitStyleService::compute(const std::vector<StyleSample>& window,
                                                       const std::vector<std::string>& changedPaths)
    {
        bo::CommitStyleProfile profile;
        const PathSets target = pathSets(changedPaths);
        std::size_t total = 0;
        std::size_t bodyWeight = 0;
        std::size_t scopeWeight = 0;
        std::vector<std::pair<std::string, std::size_t>> frequency;
        std::vector<std::pair<std::string, std::size_t>> byPath;
        std::map<std::string, std::size_t> types;
        std::vector<std::size_t> lengths;

        std::vector<std::string> matchedScopes;
        std::size_t age = 0;
        for (const auto& sample : window)
        {
            if (age == kWindow) break;
            const std::size_t weight = kWindow - age++;
            total += weight;
            bodyWeight += sample.hasBody ? weight : 0;
            lengths.push_back(characters(sample.subject));
            const auto conventional = parseConventional(sample.subject);
            if (!conventional) continue;
            ++profile.conventionalCommits;
            types[conventional->type] += weight;
            if (conventional->scope.empty() || looksLikeReference(conventional->scope)) continue;

            scopeWeight += weight;
            vote(frequency, conventional->scope, weight);
            const PathSets old = pathSets(sample.paths);
            const std::size_t factor = intersects(target.files, old.files) ? 8
                : intersects(target.folders, old.folders)                 ? 4
                : intersects(target.tops, old.tops)                       ? 2
                                                                          : 1;
            vote(byPath, conventional->scope, weight * factor);
            if (factor >= 4) matchedScopes.push_back(conventional->scope);
        }

        profile.sampledCommits = age;
        profile.expectBody = 2 * bodyWeight > total;
        profile.expectScope = total > 0 && 2 * scopeWeight > total;
        profile.frequentScope = winner(frequency);
        if (profile.expectScope) profile.suggestedScope = winner(byPath);
        profile.scopeMatchesPaths = !profile.suggestedScope.empty()
            && std::ranges::find(matchedScopes, profile.suggestedScope) != matchedScopes.end();
        profile.types.assign(types.begin(), types.end());
        std::ranges::stable_sort(profile.types, [](const auto& a, const auto& b) { return a.second > b.second; });
        if (!lengths.empty())
        {
            std::ranges::sort(lengths);
            profile.medianSubjectLength = lengths[lengths.size() / 2];
        }
        profile.language = language(window);

        // A change made only of CI files is "ci", whatever the models think (task 7.9: none of three chose it)
        std::string_view implied;
        for (const auto& path : changedPaths)
        {
            const std::string_view type = EvidencePathPolicy::impliedType(path);
            if (type.empty() || (!implied.empty() && type != implied))
            {
                implied = {};
                break;
            }
            implied = type;
        }
        if (!implied.empty() && types.contains(std::string(implied))) profile.pathType = std::string(implied);
        return profile;
    }

    std::expected<bo::CommitStyleProfile, bo::EvidenceError>
    CommitStyleService::profile(const std::filesystem::path& repository, const std::string_view revision,
                                const std::vector<std::string>& changedPaths, const std::stop_token stopToken) const
    {
        const auto run = [&](std::vector<std::string> args) -> std::expected<git::bo::GitProcessResult, bo::EvidenceError>
        {
            const git::bo::GitCommand command{
                .args = std::move(args),
                .workingDirectory = repository,
                .lockPolicy = git::bo::GitLockPolicy::NoOptionalLocks,
                .extraEnvironment = {{"GIT_NO_LAZY_FETCH", "1"}, {"GIT_TERMINAL_PROMPT", "0"}},
            };
            auto result = git_.execute(command, stopToken);
            if (stopToken.stop_requested() || (result && result->cancelled))
                return std::unexpected(bo::EvidenceError{.kind = bo::EvidenceError::Kind::Cancelled, .message = "Cancelled."});
            if (!result)
                return std::unexpected(bo::EvidenceError{.kind = bo::EvidenceError::Kind::GitFailed, .message = result.error().message});
            return std::move(*result);
        };

        const std::string rev(revision);
        auto exists = run({"rev-parse", "--verify", "--quiet", rev + "^{commit}"});
        if (!exists) return std::unexpected(exists.error());
        if (exists->exitCode != 0) return bo::CommitStyleProfile{}; // no commit yet

        // Twice the window, so that fixup!/squash! commits left out still leave a full window
        auto log = run({"log", "--no-merges", "-n", std::to_string(2 * kWindow), "-z", "--name-only", "--find-renames=50%",
                        "--format=%x1e%H%x1f%s%x1f%b%x1f", rev, "--"});
        if (!log) return std::unexpected(log.error());
        if (log->exitCode != 0)
        {
            return std::unexpected(bo::EvidenceError{.kind = bo::EvidenceError::Kind::GitFailed,
                                                     .message = std::string(core::trim(log->stderrBytes))});
        }
        auto samples = parseLog(log->stdoutBytes);
        std::erase_if(samples, [](const StyleSample& s) { return s.subject.starts_with("fixup!") || s.subject.starts_with("squash!"); });
        if (samples.size() > kWindow) samples.resize(kWindow);
        return compute(samples, changedPaths);
    }
} // namespace gf::ai::bl
