#include "desktop/services/git_provider_api_client.hpp"

#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QCoreApplication>

namespace gf::desktop::services
{
    namespace
    {
        QNetworkRequest createApiRequest(const QUrl& url,
                                         const QByteArray& acceptHeader = {},
                                         const QByteArray& authHeaderName = {},
                                         const QByteArray& authHeaderValue = {})
        {
            QNetworkRequest request(url);
            request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("GitFlux-Desktop"));
            if (!acceptHeader.isEmpty())
            {
                request.setRawHeader("Accept", acceptHeader);
            }
            if (!authHeaderName.isEmpty() && !authHeaderValue.isEmpty())
            {
                request.setRawHeader(authHeaderName, authHeaderValue);
            }
            return request;
        }

        QString extractJsonApiErrorMessage(const QByteArray& body)
        {
            const auto errDoc = QJsonDocument::fromJson(body);
            if (!errDoc.isObject())
            {
                return {};
            }
            const auto errObj = errDoc.object();
            if (errObj.contains(QStringLiteral("error")))
            {
                const auto subErr = errObj.value(QStringLiteral("error"));
                if (subErr.isObject())
                {
                    return subErr.toObject().value(QStringLiteral("message")).toString();
                }
                if (subErr.isString())
                {
                    return subErr.toString();
                }
            }
            if (errObj.contains(QStringLiteral("message")))
            {
                return errObj.value(QStringLiteral("message")).toString();
            }
            return {};
        }

        template <typename OnJson, typename OnError>
        void executeJsonGet(QNetworkAccessManager* nam,
                            QObject* context,
                            const QNetworkRequest& request,
                            OnJson&& onJson,
                            OnError&& onError)
        {
            auto* reply = nam->get(request);
            QObject::connect(reply, &QNetworkReply::finished, context,
                             [reply,
                              onJson = std::forward<OnJson>(onJson),
                              onError = std::forward<OnError>(onError)]()
            {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QString apiMsg = extractJsonApiErrorMessage(reply->readAll());
                    onError(statusCode, apiMsg, reply->errorString());
                    return;
                }

                QJsonParseError parseErr{};
                const auto doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
                onJson(doc, parseErr);
            });
        }

        core::git::bo::RemoteRepositoryItem parseGitHubLikeRepoItem(const QJsonObject& obj,
                                                                    const QString& starsKey)
        {
            core::git::bo::RemoteRepositoryItem item;
            item.name = obj.value(QStringLiteral("name")).toString().toStdString();
            item.fullName = obj.value(QStringLiteral("full_name")).toString().toStdString();
            item.description = obj.value(QStringLiteral("description")).toString().toStdString();
            item.isPrivate = obj.value(QStringLiteral("private")).toBool();
            item.defaultBranch = obj.value(QStringLiteral("default_branch")).toString(QStringLiteral("main"))
                                     .toStdString();
            item.httpsUrl = obj.value(QStringLiteral("clone_url")).toString().toStdString();
            item.sshUrl = obj.value(QStringLiteral("ssh_url")).toString().toStdString();
            item.updatedAt = obj.value(QStringLiteral("updated_at")).toString().toStdString();
            item.starsCount = obj.value(starsKey).toInt();
            item.forksCount = obj.value(QStringLiteral("forks_count")).toInt();
            return item;
        }

        QByteArray buildBitbucketAuthHeader(const core::git::bo::GitProviderProfile& profile, const QString& token)
        {
            if (!profile.username.empty())
            {
                const QString credentials = QStringLiteral("%1:%2").arg(QString::fromStdString(profile.username), token);
                return QStringLiteral("Basic %1").arg(QString::fromLatin1(credentials.toUtf8().toBase64())).toUtf8();
            }
            return QStringLiteral("Bearer %1").arg(token).toUtf8();
        }

        QStringList extractBitbucketWorkspaceSlugs(const QJsonDocument& doc, const std::string& fallbackUsername)
        {
            QStringList slugs;
            if (doc.isObject())
            {
                const auto arr = doc.object().value(QStringLiteral("values")).toArray();
                for (const auto& val : arr)
                {
                    if (!val.isObject()) continue;
                    const auto slug = val.toObject().value(QStringLiteral("workspace")).toObject()
                                          .value(QStringLiteral("slug")).toString();
                    if (!slug.isEmpty() && !slugs.contains(slug))
                    {
                        slugs.append(slug);
                    }
                }
            }
            if (slugs.isEmpty() && !fallbackUsername.empty())
            {
                slugs.append(QString::fromStdString(fallbackUsername));
            }
            return slugs;
        }

        core::git::bo::RemoteRepositoryItem parseBitbucketRepoItem(const QJsonObject& obj)
        {
            core::git::bo::RemoteRepositoryItem item;
            item.name = obj.value(QStringLiteral("name")).toString().toStdString();
            item.fullName = obj.value(QStringLiteral("full_name")).toString().toStdString();
            item.description = obj.value(QStringLiteral("description")).toString().toStdString();
            item.isPrivate = obj.value(QStringLiteral("is_private")).toBool();

            const auto cloneLinks = obj.value(QStringLiteral("links")).toObject()
                                       .value(QStringLiteral("clone")).toArray();
            for (const auto& cl : cloneLinks)
            {
                const auto cObj = cl.toObject();
                const auto cName = cObj.value(QStringLiteral("name")).toString();
                const auto href = cObj.value(QStringLiteral("href")).toString().toStdString();
                if (cName == QStringLiteral("https"))
                {
                    item.httpsUrl = href;
                }
                else if (cName == QStringLiteral("ssh"))
                {
                    item.sshUrl = href;
                }
            }

            if (item.sshUrl.empty() && !item.fullName.empty())
            {
                item.sshUrl = "git@bitbucket.org:" + item.fullName + ".git";
            }
            if (item.httpsUrl.empty() && !item.fullName.empty())
            {
                item.httpsUrl = "https://bitbucket.org/" + item.fullName + ".git";
            }

            item.updatedAt = obj.value(QStringLiteral("updated_on")).toString().toStdString();
            return item;
        }

        QString formatBitbucketWorkspacesError(const int statusCode, const QString& apiMsg, const QString& networkErr)
        {
            if (!apiMsg.isEmpty())
            {
                return QCoreApplication::translate("GitProviderApiClient", "Bitbucket (%1): %2. Create an 'API token with scopes' at id.atlassian.com with the 'read:repository:bitbucket' scope.")
                       .arg(statusCode).arg(apiMsg);
            }
            if (statusCode == 401)
            {
                return QCoreApplication::translate("GitProviderApiClient", "Authentication failed (HTTP 401). Check your email and token: at id.atlassian.com create an 'API token with scopes' selecting Bitbucket and the 'read:repository:bitbucket' scope.");
            }
            if (statusCode == 403)
            {
                return QStringLiteral(
                    "Accesso negato (HTTP 403). Assicurati che l'API token abbia lo scope 'read:repository:bitbucket'.");
            }
            return QCoreApplication::translate("GitProviderApiClient", "Bitbucket API error (%1): %2").arg(statusCode).arg(networkErr);
        }
    } // namespace
    GitProviderApiClient::GitProviderApiClient(QNetworkAccessManager* nam, QObject* parent)
        : QObject(parent), m_nam(nam)
    {
    }

    void GitProviderApiClient::fetchRepositories(
        const QString& profileId,
        const core::git::bo::GitProviderProfile& profile,
        const QString& decryptedToken
    )
    {
        switch (profile.providerType)
        {
        case core::git::bo::GitProviderType::GitHub:
            fetchGitHub(profileId, profile, decryptedToken);
            break;
        case core::git::bo::GitProviderType::GitLab:
            fetchGitLab(profileId, profile, decryptedToken);
            break;
        case core::git::bo::GitProviderType::Bitbucket:
            fetchBitbucket(profileId, profile, decryptedToken);
            break;
        case core::git::bo::GitProviderType::Custom:
            fetchCustom(profileId, profile, decryptedToken);
            break;
        }
    }

    void GitProviderApiClient::fetchGitHub(
        const QString& profileId,
        const core::git::bo::GitProviderProfile& profile,
        const QString& token
    )
    {
        QUrl url;
        if (!token.isEmpty())
        {
            url = QUrl(QStringLiteral(
                "https://api.github.com/user/repos?per_page=100&sort=updated&visibility=all&affiliation=owner,collaborator,organization_member"));
        }
        else if (!profile.username.empty())
        {
            url = QUrl(QStringLiteral("https://api.github.com/users/%1/repos?per_page=100&sort=updated")
                .arg(QString::fromStdString(profile.username)));
        }
        else
        {
            emit fetchFailed(profileId, QCoreApplication::translate("GitProviderApiClient", "No GitHub token or username configured."));
            return;
        }

        auto request = createApiRequest(
            url,
            "application/vnd.github+json",
            token.isEmpty() ? QByteArray{} : QByteArray("Authorization"),
            token.isEmpty() ? QByteArray{} : QStringLiteral("Bearer %1").arg(token).toUtf8());
        request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");

        executeJsonGet(
            m_nam, this, request,
            [this, profileId](const QJsonDocument& doc, const QJsonParseError& parseErr)
            {
                if (parseErr.error != QJsonParseError::NoError || !doc.isArray())
                {
                    emit fetchFailed(profileId, QCoreApplication::translate("GitProviderApiClient", "Invalid GitHub JSON response"));
                    return;
                }

                std::vector<core::git::bo::RemoteRepositoryItem> items;
                const auto arr = doc.array();
                items.reserve(arr.size());
                for (const auto& val : arr)
                {
                    if (val.isObject())
                    {
                        items.push_back(parseGitHubLikeRepoItem(val.toObject(), QStringLiteral("stargazers_count")));
                    }
                }
                emit repositoriesFetched(profileId, items);
            },
            [this, profileId](const int statusCode, const QString& apiMsg, const QString& networkErr)
            {
                if (statusCode == 401)
                {
                    emit fetchFailed(profileId, apiMsg.isEmpty()
                                                    ? QCoreApplication::translate("GitProviderApiClient", "Invalid or expired token (HTTP 401). Check the token you entered.")
                                                    : QStringLiteral("GitHub: %1 (HTTP 401)").arg(apiMsg));
                }
                else if (statusCode == 403)
                {
                    emit fetchFailed(profileId, apiMsg.isEmpty()
                                                    ? QCoreApplication::translate("GitProviderApiClient", "Insufficient permissions (HTTP 403). Make sure the token has the 'repo' scope to list private repositories.")
                                                    : QStringLiteral("GitHub: %1 (HTTP 403)").arg(apiMsg));
                }
                else
                {
                    emit fetchFailed(
                        profileId, QCoreApplication::translate("GitProviderApiClient", "GitHub API error (%1): %2").arg(statusCode).arg(
                            apiMsg.isEmpty() ? networkErr : apiMsg));
                }
            });
    }

    void GitProviderApiClient::fetchGitLab(
        const QString& profileId,
        const core::git::bo::GitProviderProfile& profile,
        const QString& token
    )
    {
        QString baseUrl = profile.customApiUrl.empty()
                              ? QStringLiteral("https://gitlab.com/api/v4")
                              : QString::fromStdString(profile.customApiUrl);
        if (baseUrl.endsWith(QLatin1Char('/'))) baseUrl.chop(1);

        const QUrl url(QStringLiteral("%1/projects?membership=true&per_page=100&order_by=updated_at").arg(baseUrl));
        const auto request = createApiRequest(
            url, {},
            token.isEmpty() ? QByteArray{} : QByteArray("PRIVATE-TOKEN"),
            token.isEmpty() ? QByteArray{} : token.toUtf8());

        executeJsonGet(
            m_nam, this, request,
            [this, profileId](const QJsonDocument& doc, const QJsonParseError&)
            {
                if (!doc.isArray())
                {
                    emit fetchFailed(profileId, QCoreApplication::translate("GitProviderApiClient", "Invalid GitLab JSON response"));
                    return;
                }

                std::vector<core::git::bo::RemoteRepositoryItem> items;
                const auto arr = doc.array();
                items.reserve(arr.size());

                for (const auto& val : arr)
                {
                    if (!val.isObject()) continue;
                    const auto obj = val.toObject();

                    core::git::bo::RemoteRepositoryItem item;
                    item.name = obj.value(QStringLiteral("name")).toString().toStdString();
                    item.fullName = obj.value(QStringLiteral("path_with_namespace")).toString().toStdString();
                    item.description = obj.value(QStringLiteral("description")).toString().toStdString();
                    const auto vis = obj.value(QStringLiteral("visibility")).toString();
                    item.isPrivate = (vis == QStringLiteral("private") || vis == QStringLiteral("internal"));
                    item.defaultBranch = obj.value(QStringLiteral("default_branch")).toString(QStringLiteral("main")).
                                             toStdString();
                    item.httpsUrl = obj.value(QStringLiteral("http_url_to_repo")).toString().toStdString();
                    item.sshUrl = obj.value(QStringLiteral("ssh_url_to_repo")).toString().toStdString();
                    item.updatedAt = obj.value(QStringLiteral("last_activity_at")).toString().toStdString();

                    items.push_back(std::move(item));
                }

                emit repositoriesFetched(profileId, items);
            },
            [this, profileId](const int, const QString&, const QString& networkErr)
            {
                emit fetchFailed(profileId, QCoreApplication::translate("GitProviderApiClient", "GitLab API error: %1").arg(networkErr));
            });
    }

    void GitProviderApiClient::fetchBitbucket(
        const QString& profileId,
        const core::git::bo::GitProviderProfile& profile,
        const QString& token
    )
    {
        if (token.isEmpty())
        {
            emit fetchFailed(
                profileId, QCoreApplication::translate("GitProviderApiClient", "Enter an App Password or Token to load the Bitbucket repositories."));
            return;
        }

        const QByteArray authHeaderVal = buildBitbucketAuthHeader(profile, token);

        // Bitbucket Cloud API 2.0 requires workspace-scoped repository listing.
        // Step 1: Discover workspaces accessible to the user via /2.0/user/workspaces
        const QUrl workspacesUrl(QStringLiteral("https://api.bitbucket.org/2.0/user/workspaces?pagelen=100"));
        const auto request = createApiRequest(workspacesUrl, "application/json", "Authorization", authHeaderVal);

        executeJsonGet(
            m_nam, this, request,
            [this, profileId, authHeaderVal, profile](const QJsonDocument& doc, const QJsonParseError&)
            {
                const QStringList workspaceSlugs = extractBitbucketWorkspaceSlugs(doc, profile.username);
                if (workspaceSlugs.isEmpty())
                {
                    emit repositoriesFetched(profileId, {});
                    return;
                }

                struct WorkspaceFetchState
                {
                    int remaining = 0;
                    std::vector<core::git::bo::RemoteRepositoryItem> allItems;
                    QString lastError;
                };

                auto state = std::make_shared<WorkspaceFetchState>();
                state->remaining = workspaceSlugs.size();

                auto finishWorkspaceBatch = [this, profileId, state]()
                {
                    if (--state->remaining > 0)
                    {
                        return;
                    }
                    if (state->allItems.empty() && !state->lastError.isEmpty())
                    {
                        emit fetchFailed(
                            profileId,
                            QCoreApplication::translate("GitProviderApiClient", "Error loading Bitbucket repositories: %1").arg(state->lastError));
                        return;
                    }
                    std::ranges::sort(state->allItems, [](const auto& a, const auto& b)
                    {
                        return a.updatedAt > b.updatedAt;
                    });
                    emit repositoriesFetched(profileId, state->allItems);
                };

                for (const auto& slug : workspaceSlugs)
                {
                    const QUrl repoUrl(
                        QStringLiteral("https://api.bitbucket.org/2.0/repositories/%1?pagelen=100&sort=-updated_on").
                        arg(slug));
                    const auto repoReq = createApiRequest(repoUrl, "application/json", "Authorization", authHeaderVal);

                    executeJsonGet(
                        m_nam, this, repoReq,
                        [state, finishWorkspaceBatch](const QJsonDocument& rDoc, const QJsonParseError&)
                        {
                            if (rDoc.isObject())
                            {
                                const auto arr = rDoc.object().value(QStringLiteral("values")).toArray();
                                for (const auto& val : arr)
                                {
                                    if (val.isObject())
                                    {
                                        state->allItems.push_back(parseBitbucketRepoItem(val.toObject()));
                                    }
                                }
                            }
                            finishWorkspaceBatch();
                        },
                        [state, finishWorkspaceBatch](const int, const QString&, const QString& networkErr)
                        {
                            state->lastError = networkErr;
                            finishWorkspaceBatch();
                        });
                }
            },
            [this, profileId](const int statusCode, const QString& apiMsg, const QString& networkErr)
            {
                emit fetchFailed(profileId, formatBitbucketWorkspacesError(statusCode, apiMsg, networkErr));
            });
    }

    void GitProviderApiClient::fetchCustom(
        const QString& profileId,
        const core::git::bo::GitProviderProfile& profile,
        const QString& token
    )
    {
        QString apiUrl = profile.customApiUrl.empty()
                             ? QStringLiteral("https://%1").arg(QString::fromStdString(profile.host))
                             : QString::fromStdString(profile.customApiUrl);

        // Strip accidental SSH port like :2222 if present
        if (apiUrl.contains(QStringLiteral(":2222")))
        {
            apiUrl.replace(QStringLiteral(":2222"), QStringLiteral(""));
        }
        if (apiUrl.endsWith(QLatin1Char('/'))) apiUrl.chop(1);

        QString baseApi = apiUrl;
        if (!baseApi.contains(QStringLiteral("/api/v1")))
        {
            baseApi.append(QStringLiteral("/api/v1"));
        }

        QUrl url;
        if (!token.isEmpty())
        {
            url = QUrl(baseApi + QStringLiteral("/user/repos?limit=100"));
        }
        else
        {
            // Without token: search all public repositories on Gitea/Forgejo instance
            url = QUrl(baseApi + QStringLiteral("/repos/search?limit=100"));
        }

        const auto request = createApiRequest(
            url, "application/json",
            token.isEmpty() ? QByteArray{} : QByteArray("Authorization"),
            token.isEmpty() ? QByteArray{} : QStringLiteral("token %1").arg(token).toUtf8());

        executeJsonGet(
            m_nam, this, request,
            [this, profileId](const QJsonDocument& doc, const QJsonParseError&)
            {
                QJsonArray arr;
                if (doc.isArray())
                {
                    arr = doc.array();
                }
                else if (doc.isObject())
                {
                    const auto obj = doc.object();
                    if (obj.contains(QStringLiteral("data")) && obj.value(QStringLiteral("data")).isArray())
                    {
                        arr = obj.value(QStringLiteral("data")).toArray();
                    }
                }

                if (arr.isEmpty() && !doc.isArray() && (!doc.isObject() || !doc.object().contains(QStringLiteral("data"))))
                {
                    emit fetchFailed(profileId, QCoreApplication::translate("GitProviderApiClient", "Invalid response from the custom server"));
                    return;
                }

                std::vector<core::git::bo::RemoteRepositoryItem> items;
                items.reserve(arr.size());
                for (const auto& val : arr)
                {
                    if (val.isObject())
                    {
                        items.push_back(parseGitHubLikeRepoItem(val.toObject(), QStringLiteral("stars_count")));
                    }
                }

                emit repositoriesFetched(profileId, items);
            },
            [this, profileId](const int statusCode, const QString&, const QString& networkErr)
            {
                emit fetchFailed(
                    profileId,
                    QCoreApplication::translate("GitProviderApiClient", "Custom server connection error (%1): %2").arg(statusCode).arg(networkErr));
            });
    }
} // namespace gf::desktop::services
