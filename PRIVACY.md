# Git Flux Privacy Policy

Effective date: 31 December 2026

This policy covers the Git Flux desktop application (WinGet package `Dokjolly0.GitFlux`, or `GitFlux.GitFlux` for
version 0.4.0), published by Dokjolly0 at <https://github.com/Dokjolly0/Git-Flux>. It explains what the application
stores, how it handles credentials, and what it sends over the network.

## Summary

- Git Flux runs on your computer. There is no Git Flux account and no Git Flux server that receives your data.
- Git Flux contains no telemetry, analytics, advertising or automatic crash reporting.
- The provider tokens you save are encrypted on your computer. They are sent only to the Git provider or server you
  configured them for, never to the publisher.
- Network requests go directly from your computer to the services described below.

## Provider tokens stored on your computer

You can save an access token for GitHub, GitLab, Bitbucket or a custom Git server (for example Gitea or Forgejo).

- **Where:** in the local Git Flux database (`gitflux.db`) in your user profile, together with the server address
  and user name of that provider.
- **How:** the token is encrypted with AES-256-GCM. The encryption key is derived from a random secret kept in
  `.local/share/GitFlux/.vault_key` in your home folder.
  - On Windows that secret is itself encrypted with the Windows Data Protection API (DPAPI) for your Windows account.
  - On Linux and macOS it is a file that only your user account can read. It is not kept in the system keychain.
- **Limits:** this protects a copied database. It does not protect against software that already runs with your user
  account's permissions.
- **Tokens from environment variables:** if no token is saved for a provider, Git Flux uses the one in
  `GITHUB_TOKEN`, `GH_TOKEN`, `GITLAB_TOKEN`, `BITBUCKET_TOKEN` or `BITBUCKET_APP_PASSWORD`, when set. When you open
  that provider's repository list, the token is also saved, encrypted as described above.

## Git credentials over HTTPS

When you clone, fetch, pull or push over HTTP(S) and a token is available for that server:

- The token is decrypted in memory and passed to that single Git process through its environment. It is not put on
  the command line and not written to the repository's Git configuration.
- A temporary credential helper gives the token to Git only for the host it belongs to.
- Git sends it to that host to authenticate the operation.

When Git Flux has no token for the server, Git uses the credential helpers configured on your system, such as
Git Credential Manager. Those tools store and handle credentials under their own terms.

For SSH, Git Flux uses your system's SSH client. It reads `~/.ssh/config` and checks which key files exist in order
to suggest settings. It does not store or send your private keys.

## What is sent to Git providers

- **Listing repositories:** when you open a configured provider, Git Flux calls its API and sends the token, if there
  is one, to authenticate: `api.github.com`, `gitlab.com`, `api.bitbucket.org`, or the server address you entered.
  For Bitbucket the user name can be sent with it. For GitHub without a token, the user name is part of the request.
- **SSH check:** for a provider with an SSH key, Git Flux can test the connection with your system's SSH client.
- **Git operations:** clone, fetch, pull and push exchange repository data and credentials with the remotes of your
  repositories. Versions after 0.4.0 can also fetch in the background, as configured in Settings.
- **Encryption in transit:** the addresses built into Git Flux use HTTPS. If you configure a server or a remote with
  an `http://` address, the token and data are sent to it **without encryption**. Use `https://` for any server that
  is not on a network you trust.

As with any connection, the provider also sees your IP address and standard request information.

## Author avatars

This feature is controlled in *Settings > Commits*. When it is off, no avatar requests are made.

- **Version 0.4.0 and earlier: off by default.** When you turn it on, commit authors' e-mail addresses are sent to
  `api.github.com`, and images are requested from GitHub or Gravatar. Requests can contain an author's name, or for
  Gravatar an MD5 hash of the e-mail address.
- **Versions after 0.4.0: on by default.** Git Flux looks up avatars on the server of the repository's remote and of
  your saved provider profiles, using the token saved for that server. Requests can contain the repository name, a
  commit identifier or, for GitLab, the author's e-mail address. Images are loaded from the address the server
  returns, which can be a third-party service such as Gravatar.

## Optional features that use the network

- **AI assistance** is off by default. If you enable it and configure an online provider, the content you choose to
  send (such as staged changes, commit messages and notes) goes to the provider address you configured, with your API
  key. Git Flux shows the content and asks for confirmation, unless you explicitly allow a repository to send without
  confirmation. The API key is encrypted on your computer in the same way as provider tokens. With the local engine,
  generation happens on your computer and the content is not sent anywhere.
- **Plugins and the local AI engine** are downloaded from GitHub, and AI models from Hugging Face, when you install them.

## Other data stored on your computer

Git Flux also stores its settings, the list and paths of your repositories, workspaces and groups, cached avatar
addresses with the related e-mail addresses, and the history of commands typed in its terminal. Commands that contain
recognizable credentials are not saved to that history. This data is not sent to the publisher.

## Sharing and third parties

The publisher does not receive, sell or share your data. Services you connect to, such as GitHub, GitLab, Bitbucket,
your own Git server, Gravatar, Hugging Face or an AI provider, process the requests they receive under their own
privacy policies.

## Keeping and deleting your data

Data stays on your computer until you delete it.

- You can remove a saved token in the provider's token settings. If one of the environment variables listed above is
  still set, Git Flux will use and save that token again; unset the variable to prevent it.
- Removing a token from Git Flux does not revoke it. Revoke it in the settings of the Git provider.
- Uninstalling the application may leave its data in place. To delete everything, close Git Flux and delete its
  application data folder (on Windows `%APPDATA%\GitFlux`), the `.local/share/GitFlux` folder in your home folder,
  and its preferences (on Windows the registry key `HKEY_CURRENT_USER\Software\GitFlux`).

## Changes and contact

Changes to this policy are published at this address, and the
[file history](https://github.com/Dokjolly0/Git-Flux/commits/main/PRIVACY.md) shows every version.

For questions, open an issue at <https://github.com/Dokjolly0/Git-Flux/issues>. Issues are public: do not include
tokens or other confidential information.
