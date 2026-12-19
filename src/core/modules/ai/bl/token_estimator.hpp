#pragma once

#include <cstddef>
#include <string_view>

namespace gf::ai::bl
{
    /// Cautious token count without a tokenizer. It splits the text like the Qwen3 pre-tokenizer (words with
    /// one leading symbol or space, single digits, symbol runs, whitespace runs; every non-ASCII character
    /// counts as a letter) and charges each piece by kind and length:
    ///
    ///   word: 1 + (length - 3) / 5    symbols: 1 (one) or 1 + length / 4    digit: 1    whitespace: 1 + length / 64
    ///
    /// Calibrated on the changed lines and inventories of the 300 GitFlux commits before 651c83ef470a: over
    /// packs of about 3,000 tokens the real Qwen3 count is 95% of the estimate at the median and never above it
    /// (99.8% at worst). Other languages and models need their own calibration; scripts/benchmarks/ai/
    /// engine_harness.py checks the packs against the real tokenizer.
    class TokenEstimator
    {
    public:
        [[nodiscard]] static std::size_t estimate(std::string_view text) noexcept;
    };
} // namespace gf::ai::bl
