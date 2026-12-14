# Git Flux — Specifica e stato di avanzamento Fase 6 (Advanced Workspace Customization & Docking Layouts)

> **Stato** — Implementazione completata. Verifiche Linux concluse, verifiche Windows e macOS in attesa di CI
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
| **6.1** | Docking Layout Engine | Modello ad albero, aree di aggancio, trascinamento, ridimensionamento e schede nella finestra principale | Completato |
| **6.2** | Workspace Layout Persistence & Presets | Ripristino versionato, preset e configurazione indipendente per workspace | Completato |
| **6.3** | Unified Action Registry | Catalogo e attivazione delle azioni tramite identificativi stabili | Completato |
| **6.4** | Context Menu Customization | Editor con anteprima, visibilità, ordine, separatori e sottomenu | Completato |
| **6.5** | Integrazione e verifica | Accessibilità, traduzioni, prestazioni e regressioni sulle tre piattaforme | Completato su Linux. Windows e macOS in attesa di CI |

## 2. Task 6.1 — Docking Layout Engine

### Disposizione nella vista repository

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

| Pannello | Destinazioni e comportamento |
|:---------|:------------------------------|
| Cronologia e diff | Il diff può sostituire la cronologia, condividere con essa un gruppo di schede o affiancarla su uno dei quattro lati. Il trascinamento della cronologia senza un diff aperto la sposta a sinistra o a destra dei dettagli. |
| Dettagli | Posizionabili a sinistra o a destra. Possono essere nascosti quando la loro colonna contiene soltanto i dettagli. |
| Staging | In Classic segue la selezione WIP. Può essere fissato in scheda con i dettagli o nella colonna opposta. Lo staging fissato resta disponibile mentre si consultano i commit e il suo diff locale resta aperto durante la navigazione della cronologia. |
| Operazioni | Può essere visualizzato con i dettagli o nella colonna opposta, dove condivide le schede con lo staging se entrambi occupano quella colonna. Mostra operazioni in corso, stato delle operazioni multiple e gli ultimi 50 esiti ricevuti durante l'apertura della finestra. |
| Terminale | Può stare sotto l'area centrale, in alto o in basso a tutta larghezza, oppure in scheda con i dettagli. |

Il trascinamento parte dalla maniglia dopo una soglia di movimento. Le zone attive e l'anteprima indicano la
destinazione. `Esc`, il rilascio all'esterno e la perdita di attivazione della finestra annullano il gesto.
Il pulsante **Layout**, accanto alle impostazioni, apre la scelta del pannello e della posizione con uno schema
di anteprima. Le modifiche ai pannelli si applicano subito. Un clic sulla maniglia apre solo le posizioni di quel
pannello. La finestra del layout include il blocco e il ripristino di Classic. I separatori si ridimensionano con
il mouse o con le frecce quando ricevono il focus.
`Maiusc` aumenta il passo. In una finestra stretta, cronologia e diff affiancati passano temporaneamente
in verticale per lasciare spazio ai contenuti e ai comandi.

La cronologia file e righe con diff aperto usa una composizione temporanea. Mantiene il lato scelto nelle
impostazioni e la suddivisione tra cronologia e dettagli. Uscendo si ritrova la disposizione di lavoro.
Il ripristino di Classic conserva le dimensioni globali già salvate e lo stato aperto o chiuso del terminale.
Le posizioni e le dimensioni sono salvate secondo le regole del 6.2. Finestre flottanti
e monitor multipli sono evoluzioni successive.

### Architettura e risultati

- Il motore C++23 compone un albero di pannelli, divisioni e schede e calcola i rettangoli di ogni pannello e
  separatore. Adatta le dimensioni minime allo spazio disponibile e mantiene unica ogni istanza. Anteprima e rilascio
  condividono la stessa validazione. [Modello](../src/core/modules/layouts/bo/dock_layout.hpp),
  [motore di layout](../src/core/modules/layouts/bl/dock_layout_engine.cpp),
  [ViewModel del docking](../src/desktop/viewmodels/dock_layout_viewmodel.cpp).
- La vista mantiene grafo, terminale, dettagli e staging durante gli spostamenti. Il passaggio fra schede conserva il
  diff caricato. La chiusura del diff libera i suoi componenti. Lo staging usa un solo editor con bozze per repository e
  filtri separati da quelli del commit. Le azioni esistenti si abilitano dopo che è disponibile lo stato del repository attivo.
  [Contenitore QML](../src/desktop/ui/qml/views/FluxDockHost.qml),
  [staging](../src/desktop/ui/qml/views/CommitStagingPane.qml).
- Il pannello Operazioni legge gli avanzamenti e gli esiti dai ViewModel esistenti. Gli esiti sono relativi alla
  finestra, così anche un'operazione conclusa dopo il cambio di scheda compare nell'elenco. [Pannello Operazioni](../src/desktop/ui/qml/views/FluxDockOperations.qml).
- I test del core coprono geometria, limiti, unicità, ripristino della composizione e mosse non valide. I test QML
  usano un repository temporaneo e verificano trascinamento, ridimensionamento, schede, diff, bozze, staging,
  cambio di repository e operazioni. [Test core](../tests/unit/dock_layout_unit_tests.cpp),
  [test Qt](../tests/unit/dock_layout_qml_tests.cpp).

La verifica Linux del 6.1 ha superato **2/2** test CTest con `linux-core-release` e **231/231** con
`linux-qt-release` in serie e Qt offscreen. Avvio verificato con `git_flux --test-startup`. La verifica su
Windows e macOS è in programma nel 6.5.

### Verifica manuale del Task 6.1

1. Aprire un diff, trascinarlo a destra della cronologia e ridimensionare i due pannelli dal separatore.
   Trascinarlo sulla zona centrale per raggrupparlo in schede. Ripetere lo spostamento e annullare con `Esc`.
2. Scrivere una bozza nel working tree e trascinare lo staging nella colonna opposta. Selezionare un commit
   e verificare che la bozza, i filtri di staging e l'elenco dei file locali restino disponibili.
3. Da **Layout → Pannelli → Operazioni**, scegliere **In scheda con i dettagli**. Creare un branch in
   un repository di prova e controllare che l'esito compaia nella scheda Operazioni.
4. Scrivere un comando nel terminale senza eseguirlo. Spostarlo in scheda con i dettagli, alternare le schede
   e controllare che il comando sia rimasto nel prompt. Bloccare il layout, poi sbloccarlo e ripristinare Classic.

## 3. Task 6.2 — Workspace Layout Persistence & Presets

La geometria della finestra rimane globale. Repository singoli e gruppi rapidi usano il layout condiviso.
Un workspace nominato parte da quella disposizione e salva le proprie modifiche separatamente, anche quando i
workspace contengono gli stessi repository.

- `WorkspaceSession.customStateJson.dockLayout` contiene la versione del formato, le destinazioni dei pannelli,
  le dimensioni preferite e il blocco del layout. Il salvataggio unisce layout e schede senza eliminare `knownMemberIds`
  o altri campi. Il debounce raggruppa le modifiche e il passaggio a un'altra sessione salva quella in uscita.
- Le anteprime, la cronologia file e righe, la geometria adattata alla finestra e i dati Git restano fuori dalla
  configurazione. Il ripristino convalida destinazioni e dimensioni. Un formato corrotto o più recente mostra Classic.
  Il salvataggio delle sole schede conserva il formato più recente.
- I preset inclusi sono **Classic**, **Code Review**, **Development** e **Focus**. Da **Layout → Preset** si può
  vedere lo schema di ciascun preset, applicarlo, salvare il layout corrente con un nome o scegliere il predefinito.
  I preset sono comuni a tutti i workspace. **Usa il layout condiviso** elimina l'override del workspace.
  **Ripristina il preset predefinito** applica il preset scelto al layout condiviso.
- Il test SQLite verifica due workspace con un repository in comune, cambi immediati e riavvio, un layout precedente
  senza override, dati non validi, conservazione di un formato futuro, preset personali e rimozione dell'override.
  [Test di persistenza](../tests/unit/dock_layout_qml_tests.cpp).

Verifica Linux completata con **2/2** test core, **232/232** test Qt e avvio headless.

## 4. Task 6.3 — Unified Action Registry

Il registro comune assegna un ID stabile, titolo traducibile, icona e contesto alle azioni di **commit**, **branch e
tag**, **working tree**, **stash**, **file** e **repository**. Le azioni possono fare riferimento al catalogo delle
scorciatoie. I menu esistenti usano la disposizione predefinita del registro. La scheda repository in Home offre
lo stesso menu da clic destro e dal pulsante delle azioni.

| ID | Destinatario |
|:---|:-------------|
| `commit.copySha` | SHA del commit cliccato |
| `commit.cherryPick` | SHA e repository |
| `branch.checkout` | Riferimento e repository |
| `file.history` | Percorso relativo e repository |
| `stash.apply` | SHA dello stash e repository |

Prima di eseguire un'azione il dispatcher ricontrolla il contesto, la disponibilità e il repository attivo. Un cambio
di scheda chiude i menu e annulla le conferme pendenti. Le azioni sugli stash risolvono lo SHA sotto il blocco del
repository per evitare di agire su un indice spostato. Le operazioni usano i ViewModel esistenti e mantengono le
conferme, anche per reset hard e rimozione dello stash. I test verificano il controllo del contesto, il menu reale,
il cambio di repository con conferma aperta e la risoluzione dello stash. [Registro](../src/desktop/qml/context_action_registry.cpp),
[test Qt](../tests/unit/context_action_registry_tests.cpp).

## 5. Task 6.4 — Context Menu Customization

In **Impostazioni → Menu contestuali** si riordinano le voci trascinando la maniglia o con le frecce quando la
maniglia ha il focus. L'icona dell'occhio mostra o nasconde una voce. **Aggiungi voce** inserisce azioni,
separatori e sottomenu. Le opzioni di una voce consentono di spostarla in un altro sottomenu.
L'anteprima segue le modifiche in tempo reale. A larghezza ridotta, **Voci del menu** e **Anteprima** si alternano.
**Personalizza questo menu…** rimane disponibile anche quando tutte le azioni sono nascoste.

La configurazione globale è salvata in `app_settings` come JSON versionato. L'importazione convalida i contesti e
gli ID ammessi e rimuove duplicati, separatori superflui e sottomenu vuoti. I sottomenu hanno un livello. Si può
importare o esportare l'intera configurazione, ripristinare il menu selezionato o ripristinarli tutti. Le
scorciatoie e le conferme continuano a usare i controlli dell'applicazione.

I test coprono la persistenza dopo la riapertura, il passaggio da file a modello, le versioni incompatibili,
l'apertura da un menu vuoto e l'effetto sul menu reale. [Editor](../src/desktop/ui/qml/views/SettingsContextMenusPage.qml),
[configurazione](../src/desktop/qml/context_menu_preferences.cpp), [test](../tests/unit/context_action_registry_tests.cpp).

## 6. Task 6.5 — Verifica e criteri di completamento

- [x] Test del core senza Qt per composizione, mosse non valide, unicità dei pannelli e limiti di dimensione.
- [x] Test Qt con eventi reali per drag, annullamento, menu, blocco e reset. Verificare la continuità del diff,
      dei filtri, del messaggio di commit e della sessione terminale.
- [x] Staging fissato e affiancamento di cronologia e diff. Verifica del cambio di repository e degli esiti delle
      operazioni con la finestra reale.
- [x] Test SQLite su due workspace con repository in comune, cambio rapido, sessioni precedenti e dati corrotti.
- [x] Test del registro e dell'editor con cambio repository a menu aperto, permessi, conferme e ripristino.
- [x] Tema chiaro e scuro, cambio tra italiano e inglese con il catalogo compilato, tastiera, dimensione minima,
      scala HiDPI 1,5× e avvio headless su Linux.
- [x] Suite core e desktop Linux. Misura del tempo di apertura, delle operazioni di docking e del picco di memoria
      con una cronologia sintetica di 2.000 commit.
- [ ] Esecuzione della suite e dell'avvio headless su Windows e macOS. Il test HiDPI è incluso nei job desktop
      esistenti. [Workflow CI](../.github/workflows/ci.yml).

La prova con 2.000 commit ridimensiona la finestra a 1.120 × 640, carica un diff e applica 100 cambi di posizione.
Verifica che grafo, diff e selezione restino gli stessi e che i cambi di layout non ricarichino i modelli.
Al termine passa al tema chiaro in italiano e torna al tema scuro in inglese. [Prova di integrazione](../tests/unit/workspace_customization_integration_tests.cpp).

Su Linux con Qt 6.12.1 sono passati **2/2** test core, **238/238** test desktop in parallelo e l'avvio headless
con locale italiano e inglese. In tre esecuzioni offscreen a scala 1,5×, l'apertura del repository sintetico
ha richiesto 131–142 ms. I 100 cambi di posizione hanno richiesto 23–26 ms complessivi, con un picco di
146–148 MiB per il processo di test. Le misure descrivono questa configurazione e questa cronologia.

Per ripetere la verifica Linux dopo la build, eseguire `ctest --preset linux-core-release`,
`QT_QPA_PLATFORM=offscreen ctest --preset linux-qt-release -j 4 --output-on-failure` e
`QT_QPA_PLATFORM=offscreen build/qt-linux/git_flux --test-startup`. La prova di integrazione è disponibile anche
da sola con `QT_QPA_PLATFORM=offscreen ctest --preset linux-qt-release -R "Workspace customization" -V`.
