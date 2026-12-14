# Git Flux — Specifica e stato di avanzamento Fase 6 (Advanced Workspace Customization & Docking Layouts)

> **Stato** — In corso, primo incremento del Task 6.1 implementato
>
> **Roadmap** — [Phase 6](../README.md)
>
> **Architettura di riferimento** — [Piano di progetto](plan.md), sezioni 3, 4, 6, 8 e 15 (personalizzazione profonda)
>
> **Prerequisiti** — [Fase 5](phase5-performance-watchers-multi-repo.md), [impostazioni e traduzioni](settings-and-i18n.md), [UI kit](ui/ui-kit.md)

## 1. Suddivisione dei task logici di Fase 6

L'utente può organizzare lo spazio di lavoro e scegliere le azioni visibili nei menu. I repository condivisi
mantengono un unico stato Git anche quando due workspace li presentano con layout diversi.

| Task | Area | Risultato atteso | Stato |
|:-----|:-----|:-----------------|:------|
| **6.1** | Docking Layout Engine | Modello ad albero, aree di aggancio, trascinamento, ridimensionamento e schede nella finestra principale | In corso |
| **6.2** | Workspace Layout Persistence & Presets | Ripristino versionato, preset e configurazione indipendente per workspace | Da iniziare |
| **6.3** | Unified Action Registry | Catalogo e attivazione delle azioni tramite identificativi stabili | Da iniziare |
| **6.4** | Context Menu Customization | Editor con anteprima, visibilità, ordine, separatori e sottomenu | Da iniziare |
| **6.5** | Integrazione e verifica | Accessibilità, traduzioni, prestazioni e regressioni sulle tre piattaforme | Avviata con i test del 6.1 |

## 2. Task 6.1 — Docking Layout Engine

### Primo incremento nella vista repository

Il layout **Classic** conserva la disposizione iniziale. La barra dei repository, i comandi Git, gli avvisi e i
dialoghi restano esterni all'area di docking.

```text
┌───────────────────────────────┬──────────────────┐
│ Cronologia o diff             │ Dettagli commit  │
│                               │ o working tree   │
├───────────────────────────────┤                  │
│ Terminale (se aperto)         │                  │
└───────────────────────────────┴──────────────────┘
```

| Area | Contenuto e comportamento |
|:-----|:--------------------------|
| Centrale | Grafo o diff aperto su richiesta. Resta sempre accessibile. |
| Laterale | Dettagli, file e staging seguono la selezione. Il pannello si sposta a sinistra o a destra. |
| Terminale | Può stare sotto l'area centrale, in alto o in basso a tutta larghezza, oppure in scheda accanto ai dettagli. |

- Il trascinamento parte dalla maniglia del pannello dopo una soglia di movimento. Le zone disponibili e l'anteprima
  indicano il risultato. Il rilascio all'esterno o Esc annullano l'operazione.
- Il menu del layout offre le stesse destinazioni da tastiera, il blocco degli spostamenti e il ritorno a Classic.
  Il ripristino riporta i dettagli a destra e il terminale sotto l'area centrale, mantenendo le dimensioni salvate
  e lo stato aperto o chiuso del terminale.
- La vista mantiene le istanze del grafo, dell'inspector e del terminale. Il diff resta caricato solo finché è aperto.
  Uno spostamento non deve avviare operazioni Git, ricaricare il repository o perdere filtri, selezioni e bozze.
- La cronologia file e righe con diff aperto usa una composizione temporanea. Mantiene il lato scelto nelle
  impostazioni, la suddivisione verticale tra grafo e dettagli e le dimensioni dedicate. Uscendo si ritrova il layout
  di lavoro.
- Le dimensioni già salvate in `SessionLayout` restano valide. Le nuove posizioni restano in memoria nel 6.1.

### Architettura e confini

- **Core C++23** — `src/core/modules/layouts/` definisce le disposizioni ammesse e costruisce un albero di pannelli,
  divisioni orizzontali/verticali e schede. Il modello garantisce un'area principale, pannelli unici e dimensioni
  compatibili con lo spazio disponibile. Il core rimane indipendente da Qt.
- **Desktop** — `DockLayoutViewModel` espone a Qt Quick lo stato del layout e le operazioni di spostamento.
  La vista usa lo stesso calcolo per l'anteprima e per il risultato.
- **QML** — `FluxDockHost` separa la disposizione dai flussi di `CommitHistoryPanel`. La gestione del drag dei branch,
  delle tab del terminale e dello staging rimane nei componenti esistenti.

L'estensione a grafo e diff indipendenti, staging separato e pannello operazioni richiede di separare i flussi oggi
accoppiati alla selezione. Verificare prima il comportamento di cronologia file, multi-selezione e bozze WIP.
Finestre flottanti e workspace multi-monitor sono evoluzioni successive.

### Risultati del primo incremento

- [Modello](../src/core/modules/layouts/bo/dock_layout.hpp) e [motore di layout](../src/core/modules/layouts/bl/dock_layout_engine.cpp).
  Il motore genera l'albero a partire dalle posizioni ammesse e calcola i rettangoli di pannelli e separatori.
- [DockLayoutViewModel](../src/desktop/viewmodels/dock_layout_viewmodel.cpp) e
  [FluxDockHost](../src/desktop/ui/qml/views/FluxDockHost.qml). Il contenitore sostituisce la suddivisione principale
  in `CommitHistoryPanel` e la gestione dell'altezza in `TerminalDockContainer`.
- `FluxDockGrip`, `FluxDockDropOverlay`, `FluxDockMenu` e `FluxDockSplitter` gestiscono le interazioni. Il menu
  **Layout dei pannelli** è raggiungibile dall'icona a griglia accanto alle impostazioni nella barra delle tab.
  Quando manca spazio, il pannello WIP scorre per mantenere accessibili sia le liste sia l'editor del commit.
- [Test del core](../tests/unit/dock_layout_unit_tests.cpp) e [test della finestra Qt](../tests/unit/dock_layout_qml_tests.cpp)
  con repository temporaneo. Per eseguire i soli test del docking dopo la build Linux usare
  `build/core-linux/gf_unit_tests '[dock]'` e `QT_QPA_PLATFORM=offscreen build/qt-linux/gf_viewmodels_tests '[dock]'`.

**Verifica Linux del primo incremento** — Superati 2 test CTest su 2 con il preset `linux-core-release` e
231 su 231 con `linux-qt-release` in serie e Qt offscreen. Avvio verificato con `git_flux --test-startup`.
I test sul docking e sulla selezione dei suggerimenti del terminale hanno superato anche cinque ripetizioni consecutive.

### Verifica manuale del Task 6.1

1. Aprire un diff e trascinare la maniglia in cima ai dettagli verso sinistra. Premere Esc e controllare che
   il diff e la posizione iniziale restino invariati. Ripetere il gesto e rilasciare nella zona evidenziata.
2. Scrivere un comando nel terminale senza eseguirlo. Trascinare la maniglia accanto a CLI nella zona
   **In scheda con i dettagli**. Passare da Dettagli a Terminale e controllare che il comando sia rimasto nel prompt.
3. Dal menu **Layout dei pannelli** scegliere **Terminale in basso a tutta larghezza**. Ridurre l'altezza della
   finestra e verificare che lo staging e il messaggio di commit siano raggiungibili anche da tastiera.
4. Bloccare il layout e verificare che le maniglie di spostamento scompaiano. Sbloccarlo e scegliere
   **Ripristina layout classico**.

## 3. Task 6.2 — Workspace Layout Persistence & Presets

- La geometria della finestra rimane globale. Repository singoli e gruppi rapidi usano il layout globale.
  I workspace nominati possono sostituirlo con una disposizione propria.
- Aggiungere `dockLayout` versionato in `WorkspaceSession.customStateJson`, conservando `knownMemberIds` e gli altri
  campi. Un solo flusso di salvataggio coordina layout e tab. Una modifica del layout deve essere salvata anche a
  tab invariate, prima di sostituire la sessione e alla chiusura.
- Salvare le preferenze dopo il rilascio o una pausa nel ridimensionamento. Escludere anteprime, modalità temporanee
  e dati Git. Convalidare versione, pannelli, profondità e dimensioni prima di ripristinare lo stato.
- Usare Classic come ripiego per dati non leggibili. Conservare i dati di una versione futura senza sovrascriverli
  al primo salvataggio automatico.
- Preset previsti — Classic, Code Review, Development, Focus e personalizzati. Consentire salvataggio con nome,
  scelta del predefinito e ripristino.

## 4. Task 6.3 — Unified Action Registry

Definire azioni con ID stabile, titolo traducibile, icona, contesti validi e collegamento opzionale a
`FluxShortcutCatalog`. Migrare progressivamente le azioni oggi in `CommitGraphMenus.qml`.

| ID proposto | Contesto | Parametro |
|:------------|:---------|:----------|
| `commit.copySha` | Commit | SHA del commit cliccato |
| `commit.cherryPick` | Commit | SHA e repository |
| `branch.checkout` | Branch | Riferimento e repository |
| `file.history` | File | Percorso relativo e repository |
| `stash.apply` | Stash | Riferimento allo stash e repository |

Il dispatcher ricontrolla la disponibilità e il destinatario al momento dell'attivazione, poi richiama i ViewModel
esistenti. Se il repository è cambiato, l'azione va annullata. Le conferme per le operazioni distruttive restano
obbligatorie anche quando cambia la posizione di una voce.

## 5. Task 6.4 — Context Menu Customization

In Impostazioni aggiungere un editor per commit, branch, WIP, stash, file e repository. Mostrare l'anteprima,
consentire di nascondere e riordinare voci, gestire separatori e sottomenu, ripristinare un menu o tutti i menu
e importare/esportare una configurazione versionata. Rendere raggiungibile l'editor anche con un menu vuoto.

Salvare inizialmente le personalizzazioni globali in `app_settings` tramite ID e ordine. Ignorare azioni sconosciute,
eliminare duplicati e separatori superflui e mantenere le scorciatoie indipendenti dalla visibilità nel menu.
La configurazione non contiene comandi shell.

## 6. Task 6.5 — Verifica e criteri di completamento

- [x] Test del core senza Qt per composizione, mosse non valide, unicità dei pannelli e limiti di dimensione.
- [x] Test Qt con eventi reali per drag, annullamento, menu, blocco e reset. Verificare la continuità del diff,
      dei filtri, del messaggio di commit e della sessione terminale.
- [ ] Test SQLite su due workspace con repository in comune, cambio rapido, sessioni precedenti e dati corrotti.
- [ ] Test del registro e dell'editor con cambio repository a menu aperto, permessi, conferme e ripristino.
- [ ] Tema chiaro e scuro, italiano e inglese, tastiera, HiDPI, dimensione minima e avvio headless.
- [ ] Suite core e desktop su Linux, Windows e macOS. Verificare memoria, tempo di apertura e reattività del grafo.
