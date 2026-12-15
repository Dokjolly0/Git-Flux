#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"

#include <string_view>

namespace gf::ai::bl
{
    /// Which changed paths may give excerpts. The rules extend those of the offline benchmark
    /// (scripts/benchmarks/ai/context_benchmark.py, SKIP), split in two:
    ///
    /// - Excluded, name included: `.env` and `.env.*` files or folders; private SSH keys (`id_rsa`, `id_dsa`,
    ///   `id_ecdsa`, `id_ed25519`, not their `.pub`); `.netrc`, `.pgpass`, `.npmrc`, `.pypirc`,
    ///   `.git-credentials`, `credentials.json`; `*.pem`, `*.pfx`, `*.p12`, `*.key`, `*.keystore`, `*.jks`.
    /// - Metadata only: `vendor`, `node_modules` and `generated` folders or files, `*.lock`, `*.min.js`,
    ///   protobuf output (`*.pb.go`, `*.pb.cc`, `*.pb.h`), `package-lock*`, `yarn.lock`.
    ///
    /// Case is ignored; a rename or copy is checked on both paths.
    class EvidencePathPolicy
    {
    public:
        [[nodiscard]] static bo::EvidencePathKind classify(std::string_view path);
        [[nodiscard]] static bo::EvidencePathKind classify(const bo::ChangedFile& file);
    };
} // namespace gf::ai::bl
