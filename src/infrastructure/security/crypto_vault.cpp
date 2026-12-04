#include "infrastructure/security/crypto_vault.hpp"
#include "core/shared/env_var.hpp"

#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/core_names.h>
#include <openssl/params.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <array>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef OSSL_KDF_PARAM_THREADS
#define OSSL_KDF_PARAM_THREADS "threads"
#endif
#ifndef OSSL_KDF_PARAM_ARGON2_LANES
#define OSSL_KDF_PARAM_ARGON2_LANES "lanes"
#endif
#ifndef OSSL_KDF_PARAM_ARGON2_MEMCOST
#define OSSL_KDF_PARAM_ARGON2_MEMCOST "memcost"
#endif

namespace gf::infra::security
{
    namespace
    {
        constexpr size_t kSaltBytes = 16;
        constexpr size_t kIvBytes = 12;
        constexpr size_t kTagBytes = 16;
        constexpr size_t kKeyBytes = 32; // 256 bits for AES-256

        // PBKDF2-HMAC-SHA256 iterations (universal across OpenSSL 1.1, 3.0, 3.1, 3.2+)
        constexpr int kPbkdf2Iterations = 100'000;

        // Argon2id KDF parameters (supported on OpenSSL 3.2+)
        constexpr uint32_t kArgon2Lanes = 1;
        constexpr uint32_t kArgon2Threads = 1;
        constexpr uint32_t kArgon2MemCost = 65536; // 64 MB
        constexpr uint32_t kArgon2Iterations = 3;

        std::expected<std::vector<unsigned char>, std::string>
        derivePbkdf2Key(const std::string& masterSecret, const std::vector<unsigned char>& salt)
        {
            if (salt.size() < 8)
            {
                return std::unexpected("Salt too short for key derivation");
            }

            std::vector<unsigned char> key(kKeyBytes);
            if (PKCS5_PBKDF2_HMAC(masterSecret.data(), static_cast<int>(masterSecret.size()),
                                  salt.data(), static_cast<int>(salt.size()),
                                  kPbkdf2Iterations, EVP_sha256(),
                                  static_cast<int>(key.size()), key.data()) != 1)
            {
                return std::unexpected("PBKDF2 key derivation failed");
            }

            return key;
        }

        std::expected<std::vector<unsigned char>, std::string>
        deriveArgon2idKey(const std::string& masterSecret, const std::vector<unsigned char>& salt)
        {
            if (salt.size() < 8)
            {
                return std::unexpected("Salt too short for Argon2id");
            }

            EVP_KDF* kdf = EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr);
            if (!kdf)
            {
                return std::unexpected("OpenSSL ARGON2ID provider not available in this OpenSSL version");
            }

            EVP_KDF_CTX* kctx = EVP_KDF_CTX_new(kdf);
            EVP_KDF_free(kdf);
            if (!kctx)
            {
                return std::unexpected("Failed to create OpenSSL KDF context");
            }

            uint32_t lanes = kArgon2Lanes;
            uint32_t threads = kArgon2Threads;
            uint32_t mem_cost = kArgon2MemCost;
            uint32_t iterations = kArgon2Iterations;

            std::array<OSSL_PARAM, 7> params{};
            params[0] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD,
                                                          const_cast<char*>(masterSecret.data()), masterSecret.size());
            params[1] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT,
                                                          const_cast<unsigned char*>(salt.data()), salt.size());
            params[2] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_THREADS, &threads);
            params[3] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &lanes);
            params[4] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &mem_cost);
            params[5] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &iterations);
            params[6] = OSSL_PARAM_construct_end();

            std::vector<unsigned char> key(kKeyBytes);
            if (EVP_KDF_derive(kctx, key.data(), key.size(), params.data()) <= 0)
            {
                EVP_KDF_CTX_free(kctx);
                return std::unexpected("Argon2id key derivation execution failed");
            }

            EVP_KDF_CTX_free(kctx);
            return key;
        }

        /// Wipes a buffer that held key material or a plaintext (not optimized away).
        template <typename Container>
        void wipe(Container& buffer) noexcept
        {
            if (!buffer.empty()) OPENSSL_cleanse(buffer.data(), buffer.size());
        }

        constexpr std::string_view kDpapiPrefix = "dpapi:";

        [[nodiscard]] std::string trimWhitespace(std::string text)
        {
            const auto notSpace = [](const unsigned char c) { return !std::isspace(c); };
            text.erase(text.begin(), std::find_if(text.begin(), text.end(), notSpace));
            text.erase(std::find_if(text.rbegin(), text.rend(), notSpace).base(), text.end());
            return text;
        }

        [[nodiscard]] bool isLegacyHexSecret(const std::string_view text)
        {
            return text.size() >= 32 && std::ranges::all_of(text, [](const unsigned char c) { return std::isxdigit(c); });
        }

#ifdef _WIN32
        /// Windows: the master secret is stored encrypted with DPAPI for the current user, so copying the
        /// file to another account or machine does not reveal it.
        [[nodiscard]] std::expected<std::string, std::string> protectForUser(const std::string& secret)
        {
            DATA_BLOB in{static_cast<DWORD>(secret.size()),
                         reinterpret_cast<BYTE*>(const_cast<char*>(secret.data()))};
            DATA_BLOB out{};
            if (!CryptProtectData(&in, L"GitFlux vault key", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            {
                return std::unexpected("Unable to protect the vault key (DPAPI error " + std::to_string(GetLastError()) + ")");
            }
            std::string stored = std::string(kDpapiPrefix) + CryptoVault::toHex(out.pbData, out.cbData);
            LocalFree(out.pbData);
            return stored;
        }

        [[nodiscard]] std::expected<std::string, std::string> unprotectForUser(const std::string_view hex)
        {
            auto blob = CryptoVault::fromHex(hex);
            if (blob.empty()) return std::unexpected("The vault key file is corrupted");
            DATA_BLOB in{static_cast<DWORD>(blob.size()), blob.data()};
            DATA_BLOB out{};
            if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            {
                return std::unexpected("Unable to unlock the vault key for this Windows user (DPAPI error " +
                                       std::to_string(GetLastError()) + ")");
            }
            std::string secret(reinterpret_cast<const char*>(out.pbData), out.cbData);
            SecureZeroMemory(out.pbData, out.cbData);
            LocalFree(out.pbData);
            return secret;
        }
#endif

        /// Creates `path` only if it does not exist (no truncation of an existing key), readable by the
        /// owner only from the first byte on POSIX. Returns false when the file already exists.
        [[nodiscard]] std::expected<bool, std::string> writeNewFileExclusive(const std::filesystem::path& path,
                                                                             const std::string& content)
        {
#ifdef _WIN32
            FILE* file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"wbx") != 0 || file == nullptr)
            {
                std::error_code ec;
                if (std::filesystem::exists(path, ec)) return false;
                return std::unexpected(std::string("Unable to create the vault key file"));
            }
            const bool ok = std::fwrite(content.data(), 1, content.size(), file) == content.size();
            const bool closed = std::fclose(file) == 0;
#else
            const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
            if (fd < 0)
            {
                if (errno == EEXIST) return false;
                return std::unexpected(std::string("Unable to create the vault key file"));
            }
            const bool ok = ::write(fd, content.data(), content.size()) == static_cast<ssize_t>(content.size());
            const bool closed = ::close(fd) == 0;
#endif
            if (!ok || !closed)
            {
                std::error_code ec;
                std::filesystem::remove(path, ec);
                return std::unexpected(std::string("Unable to write the vault key file"));
            }
            return true;
        }

        /// Replaces `path` atomically (temporary file in the same folder, then rename).
        [[nodiscard]] bool replaceFileAtomically(const std::filesystem::path& path, const std::string& content)
        {
            std::vector<unsigned char> nonce(8);
            if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) <= 0) return false;
            auto tmp = path;
            tmp += ".tmp-" + CryptoVault::toHex(nonce);
            if (auto created = writeNewFileExclusive(tmp, content); !created || !*created) return false;
            std::error_code ec;
            std::filesystem::rename(tmp, path, ec);
            if (ec) std::filesystem::remove(tmp, ec);
            return !ec;
        }

        std::filesystem::path getDefaultVaultDir()
        {
            if (const auto home = core::getUserHomeDir())
            {
                return *home / ".local" / "share" / "GitFlux";
            }
            return std::filesystem::current_path() / ".gitflux_vault";
        }
    } // namespace

    CryptoVault::CryptoVault(std::filesystem::path keyStorageDir)
        : m_keyStorageDir(keyStorageDir.empty() ? getDefaultVaultDir() : std::move(keyStorageDir))
    {
    }

    std::string CryptoVault::toHex(const unsigned char* data, const size_t length)
    {
        std::ostringstream oss;
        for (size_t i = 0; i < length; ++i)
        {
            oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(data[i]);
        }
        return oss.str();
    }

    std::string CryptoVault::toHex(const std::vector<unsigned char>& data)
    {
        return toHex(data.data(), data.size());
    }

    std::vector<unsigned char> CryptoVault::fromHex(const std::string_view hex)
    {
        // Strict: only [0-9a-fA-F] pairs (strtoul also took "+a", "-1" or " a")
        const auto nibble = [](const char c) -> int
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        std::vector<unsigned char> bytes;
        if (hex.size() % 2 != 0) return bytes;
        bytes.reserve(hex.size() / 2);
        for (size_t i = 0; i < hex.size(); i += 2)
        {
            const int hi = nibble(hex[i]);
            const int lo = nibble(hex[i + 1]);
            if (hi < 0 || lo < 0) return {};
            bytes.push_back(static_cast<unsigned char>((hi << 4) | lo));
        }
        return bytes;
    }

    CryptoVault::~CryptoVault()
    {
        wipe(m_cachedMasterSecret);
    }

    std::expected<std::string, std::string> CryptoVault::getOrCreateMasterSecret() const
    {
        const std::lock_guard lock(m_masterSecretMutex);
        if (!m_cachedMasterSecret.empty())
        {
            return m_cachedMasterSecret;
        }

        std::error_code ec;
        std::filesystem::create_directories(m_keyStorageDir, ec);
        const auto keyPath = m_keyStorageDir / ".vault_key";

        // Reads the stored key. Any file that exists but cannot be read or parsed is an error, never a
        // reason to create a new key: that would make every saved token undecryptable.
        const auto load = [&]() -> std::expected<std::string, std::string>
        {
            std::string content;
            {
                // Closed before a migration rewrites the file (Windows cannot replace an open file)
                std::ifstream file(keyPath, std::ios::in | std::ios::binary);
                if (!file) return std::unexpected(std::string("Unable to read the vault key file"));
                content.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                if (file.bad()) return std::unexpected(std::string("Unable to read the vault key file"));
            }
            content = trimWhitespace(std::move(content));
#ifdef _WIN32
            if (content.starts_with(kDpapiPrefix))
            {
                return unprotectForUser(std::string_view(content).substr(kDpapiPrefix.size()));
            }
#endif
            if (isLegacyHexSecret(content))
            {
#ifdef _WIN32
                // Key written in clear by an older version: protect it in place (same secret)
                if (auto stored = protectForUser(content)) (void)replaceFileAtomically(keyPath, *stored);
#endif
                return content;
            }
            return std::unexpected(std::string("The vault key file is corrupted"));
        };

        const bool exists = std::filesystem::exists(keyPath, ec);
        if (ec) return std::unexpected("Unable to access the vault key file: " + ec.message());
        // An empty regular file is a key creation that never completed: nothing can have been encrypted with it.
        // Any error inspecting the existing path (temporary AV lock, permissions...) or a non-regular entry
        // must abort without deleting `.vault_key`, otherwise previously encrypted tokens become undecryptable.
        if (exists)
        {
            const auto st = std::filesystem::symlink_status(keyPath, ec);
            if (ec) return std::unexpected("Unable to inspect the vault key file: " + ec.message());
            if (!std::filesystem::is_regular_file(st))
            {
                return std::unexpected(std::string("The vault key path is not a regular file"));
            }
            const auto keyFileSize = std::filesystem::file_size(keyPath, ec);
            if (ec) return std::unexpected("Unable to inspect the vault key file: " + ec.message());
            if (keyFileSize > 0)
            {
                auto loaded = load();
                if (!loaded) return std::unexpected(loaded.error());
                m_cachedMasterSecret = std::move(*loaded);
                return m_cachedMasterSecret;
            }
            std::filesystem::remove(keyPath, ec);
        }

        // Generate a random 256-bit master secret (OpenSSL CSPRNG only)
        std::vector<unsigned char> rawKey(32);
        if (RAND_bytes(rawKey.data(), static_cast<int>(rawKey.size())) <= 0)
        {
            return std::unexpected(std::string("The system random generator is not available"));
        }
        std::string newSecret = toHex(rawKey);
        wipe(rawKey);

#ifdef _WIN32
        auto stored = protectForUser(newSecret);
        if (!stored)
        {
            wipe(newSecret);
            return std::unexpected(stored.error());
        }
        const std::string fileContent = std::move(*stored);
#else
        const std::string& fileContent = newSecret;
#endif
        auto created = writeNewFileExclusive(keyPath, fileContent);
        if (!created)
        {
            wipe(newSecret);
            return std::unexpected(created.error());
        }
        if (!*created)
        {
            // Another GitFlux instance created it meanwhile: use that one
            wipe(newSecret);
            auto loaded = load();
            if (!loaded) return std::unexpected(loaded.error());
            m_cachedMasterSecret = std::move(*loaded);
            return m_cachedMasterSecret;
        }

        m_cachedMasterSecret = std::move(newSecret);
        return m_cachedMasterSecret;
    }

    std::expected<core::git::bo::EncryptedSecret, std::string>
    CryptoVault::encryptWithMasterSecret(const std::string& plaintext, const std::string& masterSecret)
    {
        if (plaintext.empty())
        {
            return core::git::bo::EncryptedSecret{};
        }

        // 1. Generate random Salt (16 bytes)
        std::vector<unsigned char> salt(kSaltBytes);
        if (RAND_bytes(salt.data(), static_cast<int>(salt.size())) <= 0)
        {
            return std::unexpected("Failed to generate random salt");
        }

        // 2. Derive 256-bit AES key via PBKDF2-HMAC-SHA256 (standard across all OpenSSL versions)
        auto keyRes = derivePbkdf2Key(masterSecret, salt);
        if (!keyRes)
        {
            return std::unexpected(keyRes.error());
        }
        auto key = std::move(*keyRes);
        struct KeyWiper { std::vector<unsigned char>& k; ~KeyWiper() { wipe(k); } } keyWiper{key};

        // 3. Generate random IV (12 bytes for GCM)
        std::vector<unsigned char> iv(kIvBytes);
        if (RAND_bytes(iv.data(), static_cast<int>(iv.size())) <= 0)
        {
            return std::unexpected("Failed to generate random IV");
        }

        // 4. Encrypt using AES-256-GCM
        EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
        if (!ctx)
        {
            return std::unexpected("Failed to create OpenSSL cipher context");
        }

        if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) <= 0 ||
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv.size()), nullptr) <= 0 ||
            EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) <= 0)
        {
            EVP_CIPHER_CTX_free(ctx);
            return std::unexpected("Failed to initialize AES-256-GCM cipher");
        }

        std::vector<unsigned char> ciphertext(plaintext.size());
        int len = 0;
        if (EVP_EncryptUpdate(ctx, ciphertext.data(), &len,
                              reinterpret_cast<const unsigned char*>(plaintext.data()),
                              static_cast<int>(plaintext.size())) <= 0)
        {
            EVP_CIPHER_CTX_free(ctx);
            return std::unexpected("AES-256-GCM encryption update failed");
        }
        int ciphertextLen = len;

        if (EVP_EncryptFinal_ex(ctx, ciphertext.data() + len, &len) <= 0)
        {
            EVP_CIPHER_CTX_free(ctx);
            return std::unexpected("AES-256-GCM encryption finalization failed");
        }
        ciphertextLen += len;
        ciphertext.resize(ciphertextLen);

        // 5. Get 16-byte authentication tag
        std::vector<unsigned char> tag(kTagBytes);
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag.size()), tag.data()) <= 0)
        {
            EVP_CIPHER_CTX_free(ctx);
            return std::unexpected("Failed to get AES-256-GCM authentication tag");
        }
        EVP_CIPHER_CTX_free(ctx);

        core::git::bo::EncryptedSecret secret;
        secret.ciphertextHex = toHex(ciphertext);
        secret.saltHex = toHex(salt);
        secret.ivHex = toHex(iv);
        secret.tagHex = toHex(tag);
        return secret;
    }

    std::expected<std::string, std::string>
    CryptoVault::decryptWithMasterSecret(const core::git::bo::EncryptedSecret& secret, const std::string& masterSecret)
    {
        if (secret.empty())
        {
            return "";
        }

        const auto salt = fromHex(secret.saltHex);
        const auto iv = fromHex(secret.ivHex);
        const auto tag = fromHex(secret.tagHex);
        const auto ciphertext = fromHex(secret.ciphertextHex);

        // Exact sizes: OpenSSL accepts a GCM tag down to 4 bytes, which would make forging far easier
        if (salt.size() != kSaltBytes || iv.size() != kIvBytes || tag.size() != kTagBytes ||
            (ciphertext.empty() && !secret.ciphertextHex.empty()))
        {
            return std::unexpected("Invalid or corrupted encrypted secret components");
        }

        // Helper to attempt AES-256-GCM decryption with a derived key
        auto tryDecryptWithKey = [&](const std::vector<unsigned char>& key) -> std::expected<std::string, std::string>
        {
            EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
            if (!ctx)
            {
                return std::unexpected("Failed to create OpenSSL cipher context for decryption");
            }

            if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) <= 0 ||
                EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv.size()), nullptr) <= 0 ||
                EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) <= 0)
            {
                EVP_CIPHER_CTX_free(ctx);
                return std::unexpected("Failed to initialize AES-256-GCM decryption");
            }

            std::vector<unsigned char> plaintext(ciphertext.size());
            int len = 0;
            if (EVP_DecryptUpdate(ctx, plaintext.data(), &len, ciphertext.data(),
                                  static_cast<int>(ciphertext.size())) <= 0)
            {
                EVP_CIPHER_CTX_free(ctx);
                return std::unexpected("AES-256-GCM decryption update failed");
            }
            int plaintextLen = len;

            // Set expected verification tag
            if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, static_cast<int>(tag.size()),
                                    const_cast<unsigned char*>(tag.data())) <= 0)
            {
                EVP_CIPHER_CTX_free(ctx);
                return std::unexpected("Failed to set verification tag");
            }

            const int finalRes = EVP_DecryptFinal_ex(ctx, plaintext.data() + len, &len);
            EVP_CIPHER_CTX_free(ctx);

            if (finalRes <= 0)
            {
                wipe(plaintext);
                return std::unexpected("Authentication tag verification failed");
            }
            plaintextLen += len;
            std::string result(reinterpret_cast<char*>(plaintext.data()), static_cast<size_t>(plaintextLen));
            wipe(plaintext);
            return result;
        };

        // 1. Primary: Try standard PBKDF2-HMAC-SHA256 key derivation
        if (auto keyRes = derivePbkdf2Key(masterSecret, salt); keyRes)
        {
            auto decRes = tryDecryptWithKey(*keyRes);
            wipe(*keyRes);
            if (decRes) return decRes;
        }

        // 2. Fallback: Try Argon2id key derivation (for secrets created with OpenSSL 3.2+ provider)
        if (auto keyRes = deriveArgon2idKey(masterSecret, salt); keyRes)
        {
            auto decRes = tryDecryptWithKey(*keyRes);
            wipe(*keyRes);
            if (decRes) return decRes;
        }

        return std::unexpected("Authentication tag verification failed: secret was tampered with or corrupted");
    }

    std::expected<core::git::bo::EncryptedSecret, std::string>
    CryptoVault::encrypt(const std::string& plaintext) const
    {
        auto masterSecret = getOrCreateMasterSecret();
        if (!masterSecret) return std::unexpected(masterSecret.error());
        struct SecretWiper { std::string& s; ~SecretWiper() { wipe(s); } } secretWiper{*masterSecret};
        return encryptWithMasterSecret(plaintext, *masterSecret);
    }

    std::expected<std::string, std::string>
    CryptoVault::decrypt(const core::git::bo::EncryptedSecret& secret) const
    {
        auto masterSecret = getOrCreateMasterSecret();
        if (!masterSecret) return std::unexpected(masterSecret.error());
        struct SecretWiper { std::string& s; ~SecretWiper() { wipe(s); } } secretWiper{*masterSecret};
        return decryptWithMasterSecret(secret, *masterSecret);
    }
} // namespace gf::infra::security
