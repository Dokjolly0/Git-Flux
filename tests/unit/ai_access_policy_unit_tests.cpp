#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_repository_mode.hpp"

#include <string>
#include <utility>

using gf::ai::bl::AiAccessPolicy;
using gf::ai::bl::AiCapability;
using namespace gf::ai::bo;

namespace
{
    constexpr AiCapability kAllCapabilities[] = {
        AiCapability::LocalAnalysis, AiCapability::LocalInference, AiCapability::ExternalSend};
}

TEST_CASE("AI preferences start off and allow sending with confirmation once enabled", "[unit][ai][policy]")
{
    const AiPreferences preferences;
    CHECK_FALSE(preferences.enabled);
    CHECK(preferences.defaultRepositoryMode == AiRepositoryMode::SendWithConfirmation);
    CHECK(preferences.repositoryModes.empty());
}

TEST_CASE("AiAccessPolicy refuses everything while AI is off, whatever the repository modes", "[unit][ai][policy]")
{
    AiPreferences preferences;
    preferences.defaultRepositoryMode = AiRepositoryMode::SendWithConfirmation;
    preferences.repositoryModes["repo_a"] = AiRepositoryMode::SendWithConfirmation;

    CHECK_FALSE(AiAccessPolicy::effectiveMode(preferences, "repo_a").has_value());
    CHECK_FALSE(AiAccessPolicy::effectiveMode(preferences, "").has_value());
    for (const auto capability : kAllCapabilities)
    {
        CHECK_FALSE(AiAccessPolicy::allows(preferences, "repo_a", capability));
        CHECK_FALSE(AiAccessPolicy::allows(preferences, "repo_b", capability));
    }
}

TEST_CASE("AiAccessPolicy applies the repository exception, else the default mode", "[unit][ai][policy]")
{
    AiPreferences preferences;
    preferences.enabled = true;
    preferences.repositoryModes["repo_local"] = AiRepositoryMode::LocalOnly;
    preferences.repositoryModes["repo_off"] = AiRepositoryMode::Disabled;

    CHECK(AiAccessPolicy::effectiveMode(preferences, "repo_other") == AiRepositoryMode::SendWithConfirmation);
    CHECK(AiAccessPolicy::effectiveMode(preferences, "") == AiRepositoryMode::SendWithConfirmation);
    CHECK(AiAccessPolicy::effectiveMode(preferences, "repo_local") == AiRepositoryMode::LocalOnly);
    CHECK(AiAccessPolicy::effectiveMode(preferences, "repo_off") == AiRepositoryMode::Disabled);

    for (const auto capability : kAllCapabilities)
    {
        CHECK(AiAccessPolicy::allows(preferences, "repo_other", capability));
        CHECK_FALSE(AiAccessPolicy::allows(preferences, "repo_off", capability));
    }
    CHECK(AiAccessPolicy::allows(preferences, "repo_local", AiCapability::LocalAnalysis));
    CHECK(AiAccessPolicy::allows(preferences, "repo_local", AiCapability::LocalInference));
    CHECK_FALSE(AiAccessPolicy::allows(preferences, "repo_local", AiCapability::ExternalSend));

    preferences.defaultRepositoryMode = AiRepositoryMode::LocalOnly;
    CHECK_FALSE(AiAccessPolicy::allows(preferences, "repo_other", AiCapability::ExternalSend));
    CHECK(AiAccessPolicy::allows(preferences, "repo_other", AiCapability::LocalAnalysis));
}

TEST_CASE("AI repository mode codes round-trip and reject unknown values", "[unit][ai][policy]")
{
    for (const auto mode : {AiRepositoryMode::SendWithConfirmation, AiRepositoryMode::SendWithoutConfirmation,
                            AiRepositoryMode::LocalOnly, AiRepositoryMode::Disabled})
    {
        CHECK(parseRepositoryMode(toCode(mode)) == mode);
    }
    CHECK_FALSE(parseRepositoryMode("").has_value());
    CHECK_FALSE(parseRepositoryMode("cloud").has_value());
    CHECK_FALSE(parseRepositoryMode("Local_Only").has_value());
}

TEST_CASE("Send without confirmation skips it only for the approved provider, URL and model", "[unit][ai][policy]")
{
    AiProviderSettings provider;
    CHECK(AiAccessPolicy::destinationKey(provider).empty()); // not configured
    provider.baseUrl = "https://api.example.com/v1";
    CHECK(AiAccessPolicy::destinationKey(provider).empty()); // no model
    provider.model = "m-1";
    const std::string key = AiAccessPolicy::destinationKey(provider);
    REQUIRE_FALSE(key.empty());

    AiPreferences preferences;
    preferences.enabled = true;
    preferences.repositoryModes["repo_a"] = AiRepositoryMode::SendWithoutConfirmation;
    preferences.unconfirmedDestination = key;

    // Sending is allowed as with confirmation; the confirmation is skipped only here
    for (const auto capability : kAllCapabilities) CHECK(AiAccessPolicy::allows(preferences, "repo_a", capability));
    CHECK(AiAccessPolicy::skipsConfirmation(preferences, "repo_a", provider));
    CHECK_FALSE(AiAccessPolicy::skipsConfirmation(preferences, "repo_b", provider)); // default: with confirmation

    for (const auto& change : {std::pair{&AiProviderSettings::baseUrl, std::string("https://other.example.com/v1")},
                               std::pair{&AiProviderSettings::model, std::string("m-2")}})
    {
        auto other = provider;
        other.*change.first = change.second;
        CHECK_FALSE(AiAccessPolicy::skipsConfirmation(preferences, "repo_a", other));
    }
    auto otherKind = provider;
    otherKind.kind = ProviderKind::Anthropic;
    CHECK_FALSE(AiAccessPolicy::skipsConfirmation(preferences, "repo_a", otherKind));

    preferences.unconfirmedDestination.clear();
    CHECK_FALSE(AiAccessPolicy::skipsConfirmation(preferences, "repo_a", provider));
    preferences.unconfirmedDestination = key;
    preferences.enabled = false;
    CHECK_FALSE(AiAccessPolicy::skipsConfirmation(preferences, "repo_a", provider));
}
