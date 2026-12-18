#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace gf::ai::bo
{
    /// How the worker turns instructions and data into the model's prompt. Declared by the model catalog, so the
    /// worker never guesses a template from the file.
    enum class LocalPromptFormat
    {
        /// ChatML with Qwen3's empty thinking block: the model answers at once (task 7.4a: with thinking on,
        /// the 256 answer tokens are spent inside <think>).
        Qwen3NoThink
    };

    /// Whether the worker may run the model on a GPU (task 7.9). Auto uses one when it is there and has the
    /// memory, the processor otherwise; Off never; On fails instead of falling back to the processor.
    enum class LocalGpuMode
    {
        Auto,
        Off,
        On
    };

    [[nodiscard]] constexpr const char* gpuModeId(const LocalGpuMode mode) noexcept
    {
        switch (mode)
        {
        case LocalGpuMode::Off: return "off";
        case LocalGpuMode::On: return "on";
        case LocalGpuMode::Auto: break;
        }
        return "auto";
    }

    /// One generation asked of gf_llm_worker (task 7.5). Sent as one JSON line on its standard input: never on
    /// the command line, never in a file.
    struct LocalEngineRequest
    {
        static constexpr int kProtocol = 1;

        std::string modelPath{};
        LocalPromptFormat format = LocalPromptFormat::Qwen3NoThink;
        std::string system{};
        std::string user{};
        /// GBNF; empty for free text.
        std::string grammar{};
        std::size_t maxTokens = 256;
        /// 0: the worker picks min(8, hardware threads / 2).
        unsigned threads = 0;
        /// Upper bound of the context; the worker allocates prompt + maxTokens, never more.
        std::size_t contextLimit = 4608;
        double temperature = 0.2;
        std::uint32_t seed = 0;
        /// Absent in the JSON means Auto; a worker without GPU support ignores the field.
        LocalGpuMode gpu = LocalGpuMode::Auto;
        /// Only tell the GPU the model would run on and its free memory, without a model or a prompt (task 7.9).
        /// The answer is one Probe event. A worker before llm-worker-v3 answers bad_request.
        bool probe = false;
    };

    /// Settings of the managed local engine (task 7.5c).
    struct LocalEngineSettings
    {
        /// A gf_llm_worker chosen by the user instead of the managed one (absolute path); empty for managed.
        std::string workerPath{};
        /// Catalog id of the chosen weights; empty for the recommended model.
        std::string modelId{};
        /// Whether the worker may use a GPU (task 7.9): Auto unless the user chose otherwise.
        LocalGpuMode gpu = LocalGpuMode::Auto;

        auto operator<=>(const LocalEngineSettings&) const = default;
    };

    /// One line the worker writes on its standard output.
    struct LocalEngineEvent
    {
        enum class Kind
        {
            Loaded,   // model loaded, prompt tokenized: promptTokens, contextTokens, loadMs
            Progress, // prompt reading: processed of promptTokens
            Done,     // text, finish ("stop" or "length"), token counts and times
            Error,    // code and message
            Probe     // answer to a probe: device ("cpu" without a usable GPU), gpuFreeBytes, gpuTotalBytes
        };

        Kind kind = Kind::Error;
        std::size_t promptTokens = 0;
        std::size_t contextTokens = 0;
        std::size_t processed = 0;
        std::size_t completionTokens = 0;
        std::uint64_t loadMs = 0;
        std::uint64_t promptMs = 0;
        std::uint64_t generationMs = 0;
        std::string text{};
        /// Done: "stop" or "length". Error: "bad_request", "model_load", "gpu", "context", "too_long", "grammar", "decode".
        std::string code{};
        /// Error: short English text for logs and the user; never prompt content.
        std::string message{};
        /// Loaded and Done: the GPU the model runs on, or "cpu". Empty from a worker that does not say.
        /// Probe: the GPU a model would run on, or "cpu".
        std::string device{};
        /// Probe: free and total memory of that GPU, 0 for "cpu".
        std::uint64_t gpuFreeBytes = 0;
        std::uint64_t gpuTotalBytes = 0;
    };
} // namespace gf::ai::bo
