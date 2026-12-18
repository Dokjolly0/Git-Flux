// gf_llm_worker: one local generation for GitFlux (Phase 7, task 7.5), on llama.cpp, without a server.
//
// GitFlux starts it for one request and ends it afterwards. The protocol is ai::bl::LocalEngineProtocol:
// one JSON request on stdin, JSON events on stdout (loaded, progress, then done or error). The worker
// opens no socket, writes no file and logs nothing: llama.cpp's log is silenced and stderr is closed, so neither
// the prompt nor the answer reaches a terminal. Cancelling means ending the process.
//
//   echo '{"protocol":1,...}' | gf_llm_worker
//
// Prompt safety: template markers are tokenized as special tokens, instructions and repository data never are,
// so a diff containing "<|im_end|>" stays plain text (LocalEngineProtocol::promptPieces).

#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/shared/utf8_path.hpp"

#include "ggml-backend.h"
#include "llama.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <cstdlib>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <cstdlib>
#else
#include <cstdlib>
#endif

namespace
{
    using gf::ai::bl::LocalEngineProtocol;
    using gf::ai::bo::LocalEngineEvent;
    using gf::ai::bo::LocalGpuMode;
    using gf::ai::bo::LocalEngineRequest;
    using Clock = std::chrono::steady_clock;

    constexpr std::size_t kMaxRequestBytes = 8 * 1024 * 1024;

    void emit(const LocalEngineEvent& event)
    {
        const std::string line = LocalEngineProtocol::encodeEvent(event);
        std::fwrite(line.data(), 1, line.size(), stdout);
        std::fflush(stdout);
    }

    int fail(const std::string& code, const std::string& message)
    {
        emit(LocalEngineEvent{.kind = LocalEngineEvent::Kind::Error, .code = code, .message = message});
        return 1;
    }

    std::uint64_t millisecondsSince(const Clock::time_point start)
    {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
    }

    struct ModelDeleter
    {
        void operator()(llama_model* model) const { llama_model_free(model); }
    };
    struct ContextDeleter
    {
        void operator()(llama_context* context) const { llama_free(context); }
    };
    struct SamplerDeleter
    {
        void operator()(llama_sampler* sampler) const { llama_sampler_free(sampler); }
    };

    /// Tokens of `text`; nothing on failure.
    std::vector<llama_token> tokenize(const llama_vocab* vocab, const std::string& text, const bool special)
    {
        if (text.empty()) return {};
        std::vector<llama_token> tokens(text.size() + 8);
        int32_t count = llama_tokenize(vocab, text.data(), static_cast<int32_t>(text.size()), tokens.data(),
                                       static_cast<int32_t>(tokens.size()), false, special);
        if (count < 0 && count != INT32_MIN)
        {
            tokens.resize(static_cast<std::size_t>(-count));
            count = llama_tokenize(vocab, text.data(), static_cast<int32_t>(text.size()), tokens.data(),
                                   static_cast<int32_t>(tokens.size()), false, special);
        }
        if (count < 0) return {};
        tokens.resize(static_cast<std::size_t>(count));
        return tokens;
    }

    std::string piece(const llama_vocab* vocab, const llama_token token)
    {
        char buffer[256];
        const int32_t length = llama_token_to_piece(vocab, token, buffer, sizeof buffer, 0, false);
        if (length >= 0) return std::string(buffer, static_cast<std::size_t>(length));
        std::string large(static_cast<std::size_t>(-length), '\0');
        const int32_t again = llama_token_to_piece(vocab, token, large.data(), static_cast<int32_t>(large.size()), 0, false);
        return again >= 0 ? large.substr(0, static_cast<std::size_t>(again)) : std::string{};
    }

    /// The folder of this executable, from the system rather than argv[0], which may be relative or invented.
    std::filesystem::path executableDirectory()
    {
        std::error_code ec;
#if defined(_WIN32)
        std::wstring buffer(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        buffer.resize(length);
        return std::filesystem::path(buffer).parent_path();
#elif defined(__APPLE__)
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::string buffer(size, '\0');
        if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
        buffer.resize(std::char_traits<char>::length(buffer.c_str()));
        return std::filesystem::weakly_canonical(buffer, ec).parent_path();
#else
        return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
    }

    /// The GPU to run on (task 7.9): a dedicated one, the one with the most free memory. Integrated GPUs are
    /// left out: they share the processor's memory and were not measured faster than it.
    ggml_backend_dev_t pickGpu()
    {
        ggml_backend_dev_t best = nullptr;
        std::size_t bestFree = 0;
        for (std::size_t i = 0; i < ggml_backend_dev_count(); ++i)
        {
            ggml_backend_dev_t device = ggml_backend_dev_get(i);
            if (ggml_backend_dev_type(device) != GGML_BACKEND_DEVICE_TYPE_GPU) continue;
            std::size_t free = 0;
            std::size_t total = 0;
            ggml_backend_dev_memory(device, &free, &total);
            if (best == nullptr || free > bestFree)
            {
                best = device;
                bestFree = free;
            }
        }
        return best;
    }


    /// Printable ASCII, at most 128 characters: the protocol's rule for a device name.
    std::string deviceName(ggml_backend_dev_t device)
    {
        const char* description = ggml_backend_dev_description(device);
        std::string name = description != nullptr && *description != '\0' ? description : ggml_backend_dev_name(device);
        std::erase_if(name, [](const char c) { return c < 0x20 || c >= 0x7f; });
        if (name.size() > 128) name.resize(128);
        return name.empty() ? std::string("gpu") : name;
    }

    unsigned defaultThreads()
    {
        const unsigned hardware = std::max(1U, std::thread::hardware_concurrency());
        return std::clamp(hardware / 2, 1U, 8U);
    }

    int run(const LocalEngineRequest& request, const std::filesystem::path& executableDir)
    {
        std::error_code ec;
#if defined(GF_LLM_BACKEND_DL)
        // CPU variants (AVX2, AVX-512...) ship next to the worker; ggml loads the best one for this processor.
        // Only that folder is searched: GGML_BACKEND_PATH, which names any library to load, is removed in main.
        if (executableDir.empty()) return fail("model_load", "The worker cannot find its own folder.");
        const auto folder = executableDir.u8string();
        ggml_backend_load_all_from_path(reinterpret_cast<const char*>(folder.c_str()));
        // A GPU module (Vulkan) that cannot load, with no driver or no loader, is simply absent: the CPU remains
        if (ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU) == nullptr)
        {
            return fail("model_load", "No CPU backend fits this processor.");
        }
#else
        (void)executableDir;
#endif
        if (request.probe)
        {
            // The GPU a model would run on and its free memory (task 7.9): GitFlux sizes the evidence from it
            ggml_backend_dev_t gpu = request.gpu == LocalGpuMode::Off ? nullptr : pickGpu();
            LocalEngineEvent answer{.kind = LocalEngineEvent::Kind::Probe, .device = "cpu"};
            if (gpu != nullptr)
            {
                std::size_t free = 0;
                std::size_t total = 0;
                ggml_backend_dev_memory(gpu, &free, &total);
                answer.device = deviceName(gpu);
                answer.gpuFreeBytes = free;
                answer.gpuTotalBytes = total;
            }
            emit(answer);
            return 0;
        }
        const std::filesystem::path modelPath = gf::core::utf8ToPath(request.modelPath);
        if (modelPath.extension() != ".gguf" || !std::filesystem::is_regular_file(modelPath, ec))
        {
            return fail("model_load", "The model file is missing or is not a .gguf file.");
        }
        llama_backend_init();
        const auto loadStart = Clock::now();

        // The GPU, when asked and when the model fits in its free memory; otherwise the processor alone. An empty
        // device list keeps every tensor and every operation on the processor (no offload of large batches).
        ggml_backend_dev_t gpu = request.gpu == LocalGpuMode::Off ? nullptr : pickGpu();
        if (gpu != nullptr)
        {
            std::size_t free = 0;
            std::size_t total = 0;
            ggml_backend_dev_memory(gpu, &free, &total);
            if (free < LocalEngineProtocol::gpuBytesNeeded(std::filesystem::file_size(modelPath, ec), request.contextLimit)) gpu = nullptr;
        }
        if (request.gpu == LocalGpuMode::On && gpu == nullptr)
        {
            return fail("gpu", "No GPU, or not enough free GPU memory for this model.");
        }
        ggml_backend_dev_t gpuDevices[2] = {gpu, nullptr};
        ggml_backend_dev_t cpuOnly[1] = {nullptr};
        const auto load = [&](const bool onGpu)
        {
            llama_model_params modelParams = llama_model_default_params();
            modelParams.devices = onGpu ? gpuDevices : cpuOnly;
            modelParams.n_gpu_layers = onGpu ? 999 : 0;
            modelParams.split_mode = LLAMA_SPLIT_MODE_NONE;
            modelParams.main_gpu = onGpu ? 0 : -1; // -1 with one GPU mode: no device at all
            return std::unique_ptr<llama_model, ModelDeleter>(llama_model_load_from_file(request.modelPath.c_str(), modelParams));
        };
        std::unique_ptr<llama_model, ModelDeleter> model = load(gpu != nullptr);
        if (!model && gpu != nullptr && request.gpu == LocalGpuMode::Auto)
        {
            gpu = nullptr; // the GPU refused the model: the processor, in the same process
            model = load(false);
        }
        if (!model) return fail("model_load", "The model could not be loaded.");
        std::string device = gpu != nullptr ? deviceName(gpu) : std::string("cpu");
        const llama_vocab* vocab = llama_model_get_vocab(model.get());

        std::vector<llama_token> prompt;
        for (const auto& part : LocalEngineProtocol::promptPieces(request.format, request.system, request.user))
        {
            const auto tokens = tokenize(vocab, part.text, part.special);
            if (part.special && tokens.size() != 1) return fail("model_load", "The model does not match its prompt format.");
            if (tokens.empty() && !part.text.empty()) return fail("bad_request", "The prompt could not be tokenized.");
            prompt.insert(prompt.end(), tokens.begin(), tokens.end());
        }

        const auto trained = static_cast<std::size_t>(std::max(0, llama_model_n_ctx_train(model.get())));
        const std::size_t limit = trained > 0 ? std::min(request.contextLimit, trained) : request.contextLimit;
        if (prompt.size() + request.maxTokens > limit)
        {
            return fail("too_long", "The prompt and the answer do not fit in the context.");
        }

        const unsigned threads = request.threads > 0 ? request.threads : defaultThreads();
        llama_context_params contextParams = llama_context_default_params();
        contextParams.n_ctx = static_cast<uint32_t>(prompt.size() + request.maxTokens);
        contextParams.n_batch = 512;
        contextParams.n_ubatch = 512;
        contextParams.n_threads = static_cast<int32_t>(threads);
        contextParams.n_threads_batch = static_cast<int32_t>(threads);
        contextParams.no_perf = true;
        std::unique_ptr<llama_context, ContextDeleter> context(llama_init_from_model(model.get(), contextParams));
        if (!context && gpu != nullptr && request.gpu == LocalGpuMode::Auto)
        {
            // No room on the GPU for the context: the processor. Same file, so the same tokens.
            gpu = nullptr;
            device = "cpu";
            model = load(false);
            if (!model) return fail("model_load", "The model could not be loaded.");
            vocab = llama_model_get_vocab(model.get());
            context.reset(llama_init_from_model(model.get(), contextParams));
        }
        if (!context) return fail("context", "The context could not be created.");

        emit(LocalEngineEvent{.kind = LocalEngineEvent::Kind::Loaded, .promptTokens = prompt.size(),
                              .contextTokens = llama_n_ctx(context.get()), .loadMs = millisecondsSince(loadStart),
                              .device = device});

        // The prompt, in batches, with progress
        const auto promptStart = Clock::now();
        const std::size_t batch = llama_n_batch(context.get());
        for (std::size_t done = 0; done < prompt.size();)
        {
            const std::size_t count = std::min(batch, prompt.size() - done);
            if (llama_decode(context.get(), llama_batch_get_one(prompt.data() + done, static_cast<int32_t>(count))) != 0)
            {
                return fail("decode", "The prompt could not be processed.");
            }
            done += count;
            emit(LocalEngineEvent{.kind = LocalEngineEvent::Kind::Progress, .promptTokens = prompt.size(), .processed = done});
        }
        const std::uint64_t promptMs = millisecondsSince(promptStart);

        // Sampling as measured in task 7.4a (llama-server's defaults at the requested temperature). The grammar is
        // checked as llama-server does: the token drawn without it is kept when the grammar accepts it, and only
        // otherwise the whole vocabulary is filtered (applying it to ~150k candidates per token costs a third of
        // the generation speed).
        std::unique_ptr<llama_sampler, SamplerDeleter> chain(llama_sampler_chain_init(llama_sampler_chain_default_params()));
        std::unique_ptr<llama_sampler, SamplerDeleter> grammar;
        if (!request.grammar.empty())
        {
            grammar.reset(llama_sampler_init_grammar(vocab, request.grammar.c_str(), "root"));
            if (!grammar) return fail("grammar", "The output grammar is invalid.");
        }
        if (request.temperature <= 0.0)
        {
            llama_sampler_chain_add(chain.get(), llama_sampler_init_greedy());
        }
        else
        {
            llama_sampler_chain_add(chain.get(), llama_sampler_init_top_k(40));
            llama_sampler_chain_add(chain.get(), llama_sampler_init_top_p(0.95F, 1));
            llama_sampler_chain_add(chain.get(), llama_sampler_init_min_p(0.05F, 1));
            llama_sampler_chain_add(chain.get(), llama_sampler_init_temp(static_cast<float>(request.temperature)));
            const uint32_t seed = request.seed != 0 ? request.seed : std::random_device{}();
            llama_sampler_chain_add(chain.get(), llama_sampler_init_dist(seed));
        }
        const auto vocabularySize = static_cast<std::size_t>(llama_vocab_n_tokens(vocab));
        std::vector<llama_token_data> candidates(vocabularySize);
        // The end of the answer: Qwen3 closes its turn with <|im_end|>, the end-of-turn token
        const llama_token endOfTurn = llama_vocab_eot(vocab) != LLAMA_TOKEN_NULL ? llama_vocab_eot(vocab) : llama_vocab_eos(vocab);
        // A line ends between two words at its length limit (task 7.9): " now" no longer fitting, the grammar
        // took "now" and the message read "catalognow"
        const auto newLine = tokenize(vocab, "\n", false);
        const auto grammarAllows = [&](const llama_token candidate)
        {
            llama_token_data single{candidate, 1.0F, 0.0F};
            llama_token_data_array one{&single, 1, -1, false};
            llama_sampler_apply(grammar.get(), &one);
            return one.data[0].logit != -std::numeric_limits<float>::infinity();
        };
        const auto sample = [&]() -> llama_token
        {
            const float* logits = llama_get_logits_ith(context.get(), -1);
            const auto fill = [&]()
            {
                for (std::size_t i = 0; i < vocabularySize; ++i)
                {
                    candidates[i] = llama_token_data{static_cast<llama_token>(i), logits[i], 0.0F};
                }
                return llama_token_data_array{candidates.data(), vocabularySize, -1, false};
            };
            llama_token_data_array all = fill();
            llama_sampler_apply(chain.get(), &all);
            llama_token token = all.data[all.selected].id;
            if (grammar)
            {
                if (!grammarAllows(token))
                {
                    // A new line where the grammar has no more lines, with the answer complete: the answer ends
                    // here (task 7.9). Forcing another character made the 1.7B model fill the line with quotes.
                    if (piece(vocab, token).starts_with('\n') && endOfTurn != LLAMA_TOKEN_NULL && grammarAllows(endOfTurn))
                    {
                        llama_sampler_accept(chain.get(), endOfTurn);
                        return endOfTurn;
                    }
                    // A word that no longer fits on the line, while a new line is allowed: the line ends before it.
                    // Only for length: every commit grammar accepts printable ASCII anywhere in a line, so such a
                    // word is refused for its length; one refused for its characters is filtered as usual.
                    const std::string text = piece(vocab, token);
                    const bool ascii = std::ranges::all_of(text, [](const char c) { return c >= 0x20 && c < 0x7f; });
                    if (text.size() > 1 && text.front() == ' ' && ascii && newLine.size() == 1 && grammarAllows(newLine.front()))
                    {
                        llama_sampler_accept(grammar.get(), newLine.front());
                        llama_sampler_accept(chain.get(), newLine.front());
                        return newLine.front();
                    }
                    all = fill();
                    llama_sampler_apply(grammar.get(), &all);
                    llama_sampler_apply(chain.get(), &all);
                    token = all.data[all.selected].id;
                }
                llama_sampler_accept(grammar.get(), token);
            }
            llama_sampler_accept(chain.get(), token);
            return token;
        };

        const auto generationStart = Clock::now();
        std::string text;
        std::size_t generated = 0;
        std::string finish = "length";
        while (generated < request.maxTokens)
        {
            llama_token token = sample();
            if (llama_vocab_is_eog(vocab, token))
            {
                finish = "stop";
                break;
            }
            text += piece(vocab, token);
            ++generated;
            if (llama_decode(context.get(), llama_batch_get_one(&token, 1)) != 0)
            {
                return fail("decode", "The answer could not be generated.");
            }
        }

        emit(LocalEngineEvent{.kind = LocalEngineEvent::Kind::Done, .promptTokens = prompt.size(),
                              .completionTokens = generated, .promptMs = promptMs,
                              .generationMs = millisecondsSince(generationStart), .text = std::move(text), .code = finish,
                              .device = device});
        return 0;
    }
} // namespace

int main()
{
#if defined(_WIN32)
    _putenv_s("GGML_BACKEND_PATH", "");
#else
    unsetenv("GGML_BACKEND_PATH");
#endif
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    // Nothing of llama.cpp may reach a terminal or a log file, since it can quote the prompt: its log is silenced
    // and stderr goes to the null device, because some parts (the grammar parser) print with fprintf directly
#if defined(_WIN32)
    constexpr const char* kNullDevice = "NUL";
#else
    constexpr const char* kNullDevice = "/dev/null";
#endif
    if (std::freopen(kNullDevice, "w", stderr) == nullptr) std::fclose(stderr); // closed: writes fail silently
    llama_log_set([](ggml_log_level, const char*, void*) {}, nullptr);

    std::string input;
    input.reserve(64 * 1024);
    char buffer[65536];
    std::size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof buffer, stdin)) > 0)
    {
        if (input.size() + read > kMaxRequestBytes) return fail("bad_request", "The request is too large.");
        input.append(buffer, read);
    }
    const auto request = LocalEngineProtocol::decodeRequest(input);
    if (!request) return fail("bad_request", request.error());

    const int status = run(*request, executableDirectory());
    llama_backend_free();
    return status;
}
