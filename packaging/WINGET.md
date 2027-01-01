# Git Flux — Windows Package Manager (WinGet) Distribution

Questo modulo gestisce la distribuzione e l'aggiornamento automatico di **Git Flux** sul catalogo ufficiale di Windows
Package Manager (`microsoft/winget-pkgs`).

---

## 📦 Dettagli Pacchetto

| Campo                   | Valore                           |
|-------------------------|----------------------------------|
| **PackageIdentifier**   | `Dokjolly0.GitFlux`              |
| **InstallerType**       | `zip` (portable)                 |
| **NestedInstallerType** | `portable`                       |
| **Target Architecture** | `x64`                            |
| **Executable**          | `git_flux.exe`                   |
| **Command Alias**       | `git-flux`                       |
| **Install Command**     | `winget install Dokjolly0.GitFlux` |

Nelle GitHub Releases ufficiali sono distribuiti due formati per Windows:

- **git-flux-<version>-windows-x64-setup.exe**: Installer moderno Inno Setup (scelta installazione utente/macchina,
  aggiunta al PATH, icona Start/Desktop).
- **git-flux-<version>-windows-x64.zip**: Pacchetto portable standalone (utilizzato attualmente dal manifest WinGet).

I file manifest inclusi in questa directory seguono lo standard **WinGet Manifest Schema v1.28.0**:

- `Dokjolly0.GitFlux.yaml`: Manifest della versione
- `Dokjolly0.GitFlux.installer.yaml`: Configurazione dell'installer ZIP portable e mappatura dell'eseguibile
- `Dokjolly0.GitFlux.locale.en-US.yaml`: Metadati, descrizione, licenza e URL ufficiali

---

## ⚙️ Automazione CI/CD (GitHub Actions)

La pipeline in `.github/workflows/release.yml` include il job automatico `publish-winget`:

1. Viene eseguito dopo ogni GitHub Release: push su `main`, tag `v*` o `workflow_dispatch` con `dry_run` disattivato.
   Salta la pubblicazione se il pacchetto non è ancora nel catalogo, se la versione c'è già o se ha già una PR aperta:
   le build ripetute della stessa versione non aprono altre PR.
2. Individua l'archivio `git-flux-<version>-windows-x64.zip` caricato nella GitHub Release.
3. Utilizza [`vedantmgoyal9/winget-releaser@v2`](https://github.com/vedantmgoyal9/winget-releaser) (basato su
   **Komac**).
4. Calcola lo SHA-256 reale dell'archivio, aggiorna i manifest e invia automaticamente una Pull Request a [
   `microsoft/winget-pkgs`](https://github.com/microsoft/winget-pkgs).
5. Non blocca la CI se il secret `WINGET_TOKEN` non è ancora configurato.

---

## 🚀 Setup Iniziale (Una Tantum)

Per abilitare il rilascio automatico continuo su WinGet sono necessari due passaggi una tantum:

### 1. Primo inserimento su `microsoft/winget-pkgs`

Poiché `winget-releaser` aggiorna pacchetti già presenti nel catalogo comunitario, la prima versione con l'ID
`Dokjolly0.GitFlux` (`0.5.0`) deve essere approvata una volta nel repository `microsoft/winget-pkgs`. Fino ad allora il
job `publish-winget` non può pubblicare.

> **Cambio di ID:** la `0.4.0` è stata pubblicata come `GitFlux.GitFlux`. Per WinGet l'ID nuovo è un pacchetto nuovo:
> dopo l'approvazione di `Dokjolly0.GitFlux` va aperta una seconda PR che rimuove `manifests/g/GitFlux/GitFlux/`. Chi ha
> installato il vecchio pacchetto deve disinstallarlo e installare quello nuovo.

È possibile effettuare il primo submit in due modi:

#### Opzione A — Tramite CLI `wingetcreate` (Consigliato)

Da una macchina Windows con terminale PowerShell:

```powershell
# Installa wingetcreate se non presente
winget install wingetcreate

# Invia la prima release con il nuovo ID
wingetcreate new https://github.com/Dokjolly0/Git-Flux/releases/download/v0.5.0/git-flux-0.5.0-windows-x64.zip
```

Segui le istruzioni interattive impostando l'ID `Dokjolly0.GitFlux`. `wingetcreate` creerà la PR per te.

#### Opzione B — Tramite PR manuale

1. Esegui un fork di [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs).
2. Crea la cartella `manifests/d/Dokjolly0/GitFlux/0.5.0/`.
3. Copia i tre file di `packaging/winget/` al suo interno.
4. Sostituisci `InstallerSha256` in `Dokjolly0.GitFlux.installer.yaml` con l'hash calcolato presente in `SHA256SUMS.txt`
   della release. In `InstallerUrl` e `ReleaseNotesUrl` usa il tag reale della release (es. `v0.5.0-build.38`).
5. Apri la Pull Request verso `microsoft/winget-pkgs:master`.

---

### 2. Configurazione del Secret `WINGET_TOKEN` in GitHub

Per consentire a GitHub Actions di aprire le PR automatiche per ogni futura versione:

1. Su GitHub, vai in **Settings** > **Developer Settings** > **Personal access tokens** > **Tokens (classic)**.
2. Clicca su **Generate new token (classic)**.
3. Seleziona i permessi:
    - `public_repo` (necessario per creare fork e aprire la PR su `microsoft/winget-pkgs`)
    - `workflow` (consigliato per prevenire lock di sincronizzazione)
4. Copia il token generato.
5. Nel repository di **GitFlux**:
    - Vai in **Settings** > **Secrets and variables** > **Actions**.
    - Clicca su **New repository secret**.
    - Nome: `WINGET_TOKEN`.
    - Valore: Incolla il PAT generato.

Da questo momento, ogni release con un nuovo numero di versione genererà in automatico la PR di aggiornamento su WinGet.
