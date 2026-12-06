#pragma once

#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/modules/terminal/bl/shell_command_catalog.hpp"
#include "core/modules/terminal/bo/git_completion_models.hpp"
#include "core/modules/terminal/bo/script_completion_models.hpp"
#include "core/modules/terminal/bo/terminal_models.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace gf::terminal::bl::detail
{
    using ActiveSegment = decltype(CommandLineTokenizer::parseActiveSegment(std::string_view{}, 0));

    [[nodiscard]] std::string toLower(std::string_view sv);
    void sortCompletionItems(std::vector<bo::CompletionItem>& items);
    [[nodiscard]] bool startsWithCaseInsensitive(std::string_view text, std::string_view prefix) noexcept;
    [[nodiscard]] std::size_t findCaseInsensitive(std::string_view text, std::string_view needle);

    void addFilesystemCompletions(const std::filesystem::path& workingDir,
                                  std::string_view prefix,
                                  bool directoriesOnly,
                                  std::vector<bo::CompletionItem>& out,
                                  std::unordered_set<std::string>& seen,
                                  int baseScore,
                                  bo::TargetOs targetOs = bo::currentTargetOs());

    void addOptionCompletions(const std::vector<bo::GitOptionSpec>& options,
                              std::string_view prefix,
                              std::vector<bo::CompletionItem>& out);

    void addCommandListCompletions(const std::vector<bo::GitCommandSpec>& commands,
                                   std::string_view prefix,
                                   bo::CompletionItemKind defaultKind,
                                   std::vector<bo::CompletionItem>& out);

    void completeInitialCommandToken(const ActiveSegment& seg,
                                     const std::filesystem::path& workingDir,
                                     bo::TargetOs targetOs,
                                     bo::TerminalShellKind shellKind,
                                     const ShellCommandCatalog* shellCatalog,
                                     bo::CompletionResult& result,
                                     std::string_view excludeCommand = {});

    void completeNonGitCommandArgs(const ActiveSegment& seg,
                                   const std::string& cmd0,
                                   const std::filesystem::path& workingDir,
                                   bool explicitTrigger,
                                   bo::TargetOs targetOs,
                                   bo::CompletionResult& result);
} // namespace gf::terminal::bl::detail
