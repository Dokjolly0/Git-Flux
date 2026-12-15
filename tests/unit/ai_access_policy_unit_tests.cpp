#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_repository_mode.hpp"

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
    for (const auto mode : {AiRepositoryMode::SendWithConfirmation, AiRepositoryMode::LocalOnly, AiRepositoryMode::Disabled})
    {
        CHECK(parseRepositoryMode(toCode(mode)) == mode);
    }
    CHECK_FALSE(parseRepositoryMode("").has_value());
    CHECK_FALSE(parseRepositoryMode("cloud").has_value());
    CHECK_FALSE(parseRepositoryMode("Local_Only").has_value());
}
