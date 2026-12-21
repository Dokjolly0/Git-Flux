# Git Flux — Fase 7 · Assistenza AI per commit e revisione

> **Stato** — Proposta tecnica del 14 dicembre 2026, rivista il 15 dicembre 2026 (preferenze per
> repository, scansione dei segreti con Gitleaks, conteggio dei token, task 7.2 suddiviso, Qwen3 4B).
> Implementazione completata per tutti i task, da 7.1 a 7b.4 (vedi gli stati in [Sequenza di realizzazione](#7-sequenza-di-realizzazione)).
> La release [`llm-worker-v3`](https://github.com/Dokjolly0/Git-Flux/releases/tag/llm-worker-v3) è pubblicata e
> fissata nel catalogo per linux-x64, windows-x64 e macos-arm64. Usa la GPU con Vulkan o Metal, e il processore
> negli altri casi; risponde alla «probe» con cui GitFlux dimensiona il contesto e consiglia il modello (7.9).
> Sostituisce la `llm-worker-v2`, che l'app propone di aggiornare. Restano aperti la firma e la notarizzazione (7.5d), le
> misure su Windows e macOS (7.6) e la qualità di 7b.2–7b.4 con i provider esterni.
>
> **Riferimenti** — [Roadmap](../README.md) · [Piano iniziale, sezione 15](plan.md) · [Prima analisi](performance/phase7-commit-context.md) · [Prove su due cronologie](performance/phase7-evidence.md)

## 1. Raccomandazione

Il primo obiettivo è permettere a chi prepara un commit di capire **che cosa sta per includere**,
verificare se le modifiche stanno bene insieme e scrivere un messaggio fedele allo staging.
L'utente sceglie se chiedere aiuto, quali dati condividere e quale testo adottare.

La parte da sviluppare in GitFlux è il **motore di analisi Git**. Deve ricavare fatti verificabili,
selezionare le prove e riconoscere le convenzioni del repository. Il modello si occupa di formulare il
testo a partire da quel contesto. Così un miglioramento dell'analisi va a vantaggio di tutti e cinque i
provider e si può misurare anche senza un modello installato.

**Primo traguardo proposto dopo le prove** — Completare il flusso di commit con un endpoint OpenAI
compatibile scelto dall'utente, anche locale. Confrontare i modelli su quel percorso prima di investire
nella distribuzione di un eseguibile multipiattaforma. Il motore gestito resta l'obiettivo per usare
GitFlux senza configurare servizi. In assenza di un provider, chi avrà abilitato le funzioni AI
potrà comunque usare l'analisi deterministica.

| Componente | Distribuzione proposta | Quando lavora |
|:--|:--|:--|
| Interruttore e controllo di accesso | Nell'app | Alla lettura e modifica delle impostazioni |
| Analisi Git, regole di privacy, anteprima e adattatori HTTP | Nell'app, usando C++23 e Qt Network già presenti | Dopo l'attivazione, su azione esplicita |
| Motore locale di inferenza basato su llama.cpp | Eseguibile separato, scaricabile per piattaforma | Solo durante una richiesta locale |
| Pesi dei modelli | File GGUF indipendenti, scaricabili e rimovibili singolarmente | Un solo modello alla volta |

Questa scelta aggiunge codice al pacchetto base. In cambio evita di distribuire separatamente la logica
che deve restare allineata con staging, editor, formati degli errori e permessi. Misurare il costo
sull'eseguibile e all'avvio. Se è significativo, valutare di estrarre anche gli adattatori. Rinviare
l'addestramento di un modello proprietario finché i test non mostrano un limite ripetibile del modello,
a parità di contesto. Nessuna raccolta di codice o delle correzioni degli utenti per addestramento.

## 2. Cosa vede l'utente

L'unico elemento sempre visibile è **Impostazioni → Generali → Abilita funzionalità AI**.
La chiave proposta è `ai.enabled`. Se manca o contiene un valore non valido, vale `false`. Un repository, un preset,
un profilo importato o la presenza di un modello su disco non possono attivarla.
Questo vale anche per inventario, componenti e sintesi locale introdotti in questa fase.
Il fatto che funzionino senza modello permette di usarli senza download dopo l'attivazione.

| Stato | Interfaccia e attività consentite |
|:--|:--|
| Disattivata | Solo l'interruttore. Niente schede, pulsanti, spazi vuoti, scorciatoie, suggerimenti, voci nei plugin o negli editor dei menu. Nessuna operazione Git aggiuntiva, scansione dei modelli, lettura di chiavi AI, rete, timer, thread o processo AI. |
| Attivata, da configurare | Compare la sezione AI con scelta del provider e del modello e con le preferenze per repository. Preselezionare il locale gestito quando disponibile. L'utente decide se scaricare qualcosa. |
| Configurata, inattiva | Sono disponibili le azioni nei punti pertinenti. Aprire un repository, digitare o cambiare lo staging non avvia analisi o inferenza. |
| In esecuzione | Mostrare origine dei dati, modello, destinazione, avanzamento e **Annulla**. Commit e operazioni Git manuali restano disponibili. |
| Disattivata durante un'operazione | Nascondere subito i controlli, annullare richieste e download, terminare il processo gestito, invalidare le risposte e liberare il contesto. Conservare il testo già accettato. Un invio già avvenuto non è revocabile. |

La disattivazione conserva i file installati. Nella sezione AI offrire separatamente **Rimuovi modello**,
**Rimuovi motore** e **Elimina credenziali**, con lo spazio recuperabile.

### Preferenze per repository

Le impostazioni sono due e hanno ruoli distinti.

1. **Generali → Abilita funzionalità AI** accende o spegne tutto. Prevale su ogni altra scelta.
2. **AI → Preferenze per repository**, visibile solo ad AI attiva, fissa una modalità predefinita
   e le eventuali eccezioni per singolo repository.

| Modalità | Effetto nel repository |
|:--|:--|
| **Consenti invio con conferma** · predefinita | Analisi locale e, su richiesta, invio al provider configurato dopo anteprima e conferma del contenuto effettivo. |
| **Invia senza conferma** · task 7.7 | Come la precedente, ma l'invio al provider approvato in Impostazioni parte senza il passo di conferma. Un altro provider, URL o modello, o un risultato della scansione dei segreti, la richiede di nuovo. |
| **Solo locale** | Analisi senza modello e motore locale gestito, quando disponibile. Nessun invio, neanche a un endpoint di loopback. |
| **Disattivata** | Nessuna azione AI nel repository. |

Il valore predefinito evita di dover abilitare l'invio repository per repository finché il motore
locale gestito (7.5) non è disponibile. **Non sostituisce il consenso**: ogni invio a un provider
esterno richiede comunque l'anteprima e la conferma descritte in [Privacy e permessi](#privacy-e-permessi).
La modalità predefinita decide se l'azione è disponibile, non se i dati partono.
Preset, layout e profili importati non modificano le preferenze per repository.

### Primo flusso nello staging

1. **Suggerisci messaggio** considera tutte le modifiche in staging nel worktree attivo, anche quelle
   nascoste dai filtri visivi. Per i file preparati in parte legge solo le porzioni in staging.
   Se lo staging è vuoto spiegare che occorre preparare le modifiche. Con conflitti irrisolti
   sospendere la generazione.
2. Mostrare sintesi locale, componenti ed esclusioni. L'utente può
   indicare in una frase il motivo della modifica, scegliere lingua e formato o lasciare **Automatico**.
   La nota è facoltativa e, se condivisa, compare nell'anteprima dei dati.
3. Per un provider esterno, far controllare e autorizzare il contenuto effettivo prima di inviarlo,
   insieme all'esito della [scansione dei segreti](#scansione-dei-segreti).
   Proporre titolo e corpo in una vista separata. **Usa titolo**, **Usa messaggio**, **Rigenera** e
   **Scarta** permettono di decidere quanto sostituire. Se esiste già una bozza, mostrare il confronto.
4. L'accettazione aggiorna soltanto i campi scelti. Il normale pulsante **Commit** resta l'unica azione
   che crea il commit. Prima di applicare ricontrollare indice e bozza. Se lo staging cambia dopo
   l'accettazione, segnalare che il testo potrebbe essere superato, senza riscriverlo o bloccare Git.

Oggi [`createWipCommit`](../src/desktop/ui/qml/views/CommitHistoryPanel.qml) può chiamare `stageAll`
quando lo staging è vuoto. La generazione deve evitare questo percorso. L'inserimento della proposta passa
per i campi di [`WipCommitBox`](../src/desktop/ui/qml/views/WipCommitBox.qml), che conserva bozze
distinte per repository. [`CommitBoxViewModel`](../src/desktop/viewmodels/commit_box_viewmodel.cpp)
continua a gestire esclusivamente il commit richiesto dall'utente.

### Esempio verificabile

Il commit `f5d38fa` introduce il watcher. Per quel cambiamento il tipo `feat` e lo scope `git` sono
coerenti con la cronologia precedente. `perf(watcher)` sarebbe plausibile per un intervento successivo
sull'efficienza. Esempio editoriale di anteprima, scritto a mano in inglese come i commit vicini.

```text
feat(git): batch filesystem events by repository

Collect changes until 200 ms pass without a new event.
Release the batch after 1 s even if events keep arriving.

Ignore temporary files and Git object and log updates.
```

**Mostra contesto usato** apre esclusivamente gli estratti forniti al modello e le esclusioni.
GitFlux conserva la corrispondenza tra estratti e righe senza affidarla al modello. I collegamenti da
ogni frase alla sua prova restano sperimentali finché una valutazione umana non ne dimostra l'affidabilità.
La tabella indica i riscontri da cercare manualmente in `src/core/modules/git/bl/` a `f5d38fa`.

| Affermazione | Riscontro |
|:--|:--|
| Valori predefiniti di 200 ms e 1 s | `git_repository_watcher_service.hpp`, righe 24–26 |
| Basta che sia trascorso uno dei due intervalli, per singolo repository | `fs_event_debouncer.cpp`, righe 65–72 |
| Esclusione dei temporanei e delle modifiche a oggetti e log Git | `fs_event_classifier.cpp`, righe 46–53 e 60–68 |

Un secondo è la soglia per rendere il gruppo pronto. Il tempo di aggiornamento dell'interfaccia dipende
anche da quando il servizio lo preleva. Evitare promesse di riduzione di CPU o latenza senza misure.
Nella [prova di selezione](performance/phase7-evidence.md) a 3.072 token i tre metodi iniziali perdono
la condizione decisiva. Il selettore che raggruppa le istruzioni recupera i quattro gruppi di riscontri
sul watcher, ma sui 18 casi riservati conserva meno fatti della rotazione semplice. La rotazione con il
percorso scritto una volta per file recupera due gruppi su quattro sul watcher e 29 fatti su 36.
Se mancano le righe necessarie, omettere il dettaglio o permettere all'utente di includerle.

### Dopo il flusso di commit · Fase 7b

| Azione su richiesta | Contesto ammesso | Risultato utile |
|:--|:--|:--|
| **Controlla la bozza** | Messaggio dell'utente autorizzato per questa azione e relativo staging | Evidenziare affermazioni prive di riscontri o una modifica importante omessa. Proporre una correzione senza sostituire il testo. |
| **Spiega selezione** | Solo il blocco di diff scelto o il commit selezionato rispetto al genitore indicato | Spiegare cosa cambia e quali aspetti verificare, con collegamenti alle righe. Distinguere test aggiunti da test effettivamente eseguiti. |
| **Riepiloga prima del push** | Intervallo esplicito tra due revisioni locali, mostrate prima dell'analisi | Preparare un riepilogo copiabile per la revisione. Segnalare se manca il riferimento remoto locale. Nessun fetch, push o pubblicazione implicita. |
| **Valuta due commit** | Lo stesso staging del flusso di commit | Proporre gruppi indipendenti con i file di ciascuno e la ragione. Un clic evidenzia i file. Nessuna modifica automatica all'indice. Spostato dopo il primo flusso perché richiede una propria valutazione. |

Queste azioni condividono le regole di privacy del commit. La selezione è visibile e vincolante.
Passare da una bozza a un commit storico non estende l'accesso al working tree.

## 3. Come costruire il contesto Git

Nell'[analisi iniziale](performance/phase7-commit-context.md) il taglio ai primi 8 KiB misura la perdita
di file. La [prova successiva](performance/phase7-evidence.md) confronta estratti a parità di token.
Il criterio principale è la presenza delle righe necessarie a sostenere i fatti chiave. La copertura
dei nomi tecnici aiuta a capire che cosa il selettore sta perdendo.

1. **Identificare il cambiamento.** Acquisire repository, worktree, `HEAD` o ramo senza primo commit,
   e un'impronta delle differenze in staging calcolata sui record grezzi, inclusi percorsi, modalità e
   identificatori completi dei blob. Verificarla prima e dopo la lettura, prima dell'invio e prima
   dell'uso. Il solo timestamp di `.git/index` può cambiare anche durante un aggiornamento dello stato.
2. **Censire i file.** Usare [`git diff --cached`](https://git-scm.com/docs/git-diff) con formati
   `--raw -z --no-abbrev` e `--numstat -z`, gestendo rinomine, cancellazioni, cambi di modo, submodule,
   binari e nomi insoliti. Leggere l'output a blocchi. Disattivare diff esterni e conversioni con `--no-ext-diff`
   e `--no-textconv`. Usare percorsi letterali e `--`. Niente letture dei file correnti per completare
   un diff parziale. Evitare recuperi impliciti da remoti nei cloni parziali tramite
   [`GIT_NO_LAZY_FETCH`](https://git-scm.com/docs/git) quando supportato. Se non è possibile garantire
   la lettura locale, fermarsi e spiegare quali dati mancano. Per modifiche massive conservare i
   conteggi per stato Git e cartella e i percorsi consentiti con più righe cambiate. Provare fino
   a otto cartelle e tre file per cartella, entro il limite disponibile. Distinguere aggiunte da
   cancellazioni ed evitare di dedurre la provenienza del codice dal solo volume.
3. **Selezionare prove.** Escludere prima i contenuti sensibili. Ridurre file generati, dipendenze
   incluse nel progetto, lockfile e binari ai metadati consentiti. Se un lockfile è l'unica modifica, descriverla
   come tale. Distribuire lo spazio fra componenti, simboli modificati, condizioni prima/dopo e test.
   Partire dalla rotazione tra file con il percorso scritto una sola volta per file. Provare ad allargare
   l'unità per tenere insieme condizioni, conseguenze e rami adiacenti, senza cambiare l'ordine della
   rotazione. Conservare, se utile, il nome della funzione dall'intestazione del diff. Un'intestazione da sola non dimostra un cambiamento.
   Un test, un file di build o un include possono essere l'intera modifica. Evitare esclusioni
   indiscriminate in base al tipo di file. L'utente può includere un blocco importante
   nel limite di spazio e nel rispetto delle esclusioni. Ogni estratto ha un identificativo locale,
   percorso, intervallo di righe e lato del diff.
4. **Riconoscere intento e relazioni.** Usare percorsi, simboli condivisi, rinomine e test correlati.
   Distinguere `feat`, `fix`, `refactor`, `perf`, `test` e `docs` solo se ci sono indizi sufficienti.
   Un nuovo test insieme al codice che verifica rafforza quel cambiamento. Un ritocco al tema senza
   legami con il watcher potrà motivare **Valuta due commit** in Fase 7b. Se l'intento è ambiguo,
   proporre una descrizione fattuale e lasciare la scelta del tipo all'utente.
5. **Ricavare lo stile in locale.** Ignorare merge, `fixup!` e `squash!`. Provare una sola finestra
   di 50 commit recenti con peso decrescente. È un punto di partenza da validare. Stimare lingua,
   lunghezza, tipo e frequenza del corpo. Distinguere la presenza dello scope dal suo valore. In
   GitFlux i percorsi hanno permesso di indovinare solo 22 scope su 95 nel campione recente.
   Offrire lo scope come suggerimento modificabile e ometterlo quando i segnali sono deboli.
   Ignorare ID di task e issue, hash e riferimenti esterni
   sia nel profilo sia nella valutazione. Inserirli solo se forniti nella nota dall'utente. Per esempio
   `(Task 5.1)` del watcher non è una convenzione da replicare. In caso di segnali discordanti, offrire
   un titolo semplice modificabile. Dare priorità alle preferenze esplicite.
6. **Generare e verificare.** Il modello riceve solo il profilo aggregato, i gruppi, le prove selezionate,
   eventuali omissioni e la nota autorizzata. GitFlux compone il prefisso e chiede testo breve.
   Mostrare il perché solo se sostenuto dai dati o dalla nota. Controllare struttura, lunghezze e
   riferimenti esterni non autorizzati. La verifica finale rimane all'utente.

Calcolare lo spazio disponibile come il minore tra limite del modello, limite scelto dall'utente e
limite dell'operazione, sottraendo istruzioni, formato e risposta riservata. Per il primo profilo locale
provare 4.096 token totali con 256 riservati alla risposta e fino a 3.072 per inventario ed estratti.
Per modelli più capaci provare anche 8.192 token di prove con un limite totale adeguato. Ogni ampliamento
rimane soggetto a privacy, costo e consenso.

**Conteggio dei token.** L'app non include un tokenizer. Stima i token dai byte del pacchetto con un
rapporto prudente, calibrato sul tokenizer di Qwen3 nelle cronologie del benchmark in modo da non
sottostimare oltre un margine dichiarato. Il rapporto è un parametro per famiglia di modelli, da
ricalibrare per lingua e per ogni modello aggiunto al catalogo. La verifica non si affida alla stima:
un harness fa produrre al motore C++ i pacchetti dei casi annotati, li conta con il tokenizer reale in
Python e controlla limite e fatti. Il motore gestito potrà usare il conteggio esatto del proprio
tokenizer. Evitare chiamate esterne per stimare i token prima del consenso. Se cambia il contenuto
dopo una riduzione, richiedere nuovamente la conferma.
Imporre limiti anche a tempo, byte letti, file ed estratti **prima** di costruire il contesto. Mostrare
la copertura, per esempio “14 file in staging, 6 con estratti, 8 solo metadati”. Se manca spazio per
un inventario completo, aggregare per componente e indicare le omissioni. Senza prove sufficienti
mostrare la sola sintesi locale. Nessuna indicizzazione permanente, database vettoriale o scansione al
cambio di scheda.

## 4. Cinque provider, una sola richiesta applicativa

Il contratto `IAIProvider` riceve una richiesta già filtrata con operazione, contesto, lingua, vincoli
di risposta, scadenza e annullamento. Restituisce una proposta oppure un errore tipizzato. L'adattatore
non ha bisogno dell'accesso al repository. I formati di rete restano fuori dal core.

| Scelta in GitFlux | Prima integrazione proposta | Configurazione |
|:--|:--|:--|
| Locale gestito | Processo di GitFlux basato su [llama.cpp](https://github.com/ggml-org/llama.cpp), senza server in ascolto | Motore e un GGUF a scelta |
| Google Gemini | [Gemini API, `generateContent`](https://ai.google.dev/api/generate-content) | Configura chiave e identificativo modello |
| OpenAI | [Responses API](https://developers.openai.com/api/reference/resources/responses/methods/create/) con `store: false` e richiesta singola | Configura chiave e identificativo modello |
| OpenAI compatibile | URL di base esplicito, ad esempio `/v1`, seguito da `/chat/completions`. Verificare le capacità di ogni endpoint. Include [Ollama](https://docs.ollama.com/api/openai-compatibility) già installato | Configura URL, modello ed eventuale chiave |
| Anthropic Claude | [Messages API](https://platform.claude.com/docs/en/api/messages/create), versione esplicita | Configura chiave e identificativo modello |

**Verifica connessione** usa una richiesta sintetica senza dati Git e avvisa se può avere un costo.
Gestire output strutturato solo dove disponibile, altrimenti validare il testo con le stesse regole.
Un rifiuto, un limite di quota o un timeout lasciano intatta la bozza. Nessun nuovo invio automatico,
cambio silenzioso di provider o passaggio dal locale al cloud.

### Privacy e permessi

- **Locale gestito** significa inferenza senza chiamate di rete. Il download è un'azione esplicita
  separata. Trattare un endpoint configurabile, anche su `localhost`, come servizio esterno al processo
  gestito. Potrebbe inoltrare i dati altrove. Permettere HTTP solo su indirizzi di loopback espliciti,
  HTTPS per il resto. Nessun reindirizzamento delle richieste contenenti codice o credenziali.
- **Conferma per invio** con nome del repository, host, provider, modello, dimensione e contenuto
  effettivo in chiaro per l'utente, escluse le credenziali di trasporto. Offrire esclusione di file
  e modalità solo metadati. Legare la conferma ai dati approvati e alla destinazione. Ogni variazione
  richiede una nuova conferma. La conservazione a destinazione dipende dal servizio, anche con opzioni
  come [`store: false` di OpenAI](https://developers.openai.com/api/docs/guides/your-data).
- **Minimizzazione** di percorsi, frammenti aggiunti e rimossi, note, scope e nomi di simboli.
  Escludere sempre, anche senza plugin, file `.env`, chiavi private e file di credenziali riconosciuti
  dal nome, omettendo anche i nomi sensibili. Le esclusioni non bloccano l'invio: tolgono i file dal
  pacchetto e l'anteprima le elenca. Bloccare l'invio se il filtraggio fallisce. Escludere autori,
  email, URL dei remote, cronologia grezza e altre bozze.
- **Credenziali separate** dai profili Git e associate alla destinazione. Riutilizzare
  [`CryptoVault`](security.md) fuori dal thread grafico, senza salvare chiavi in chiaro in `app_settings`
  o esportarle nei preset. Niente prompt, diff, risposte, token o errori grezzi dei provider nei log.
- **Contenuto non attendibile.** Commenti nel codice, nomi di file e messaggi precedenti possono contenere
  [istruzioni ingannevoli](https://genai.owasp.org/llmrisk/llm01-prompt-injection/). Separare dati e
  istruzioni. Il modello non dispone di comandi Git, shell, strumenti, accesso a file o navigazione.
  Rendere l'output come testo semplice. Solo GitFlux risolve i riferimenti alle prove già acquisite.

### Scansione dei segreti

La scansione dipende dal plugin [Gitleaks](plugins.md). GitFlux non introduce un proprio rilevatore
di segreti oltre alle esclusioni per nome. Riguarda solo gli invii a un provider esterno. L'inferenza
locale gestita non lascia la macchina.

| Situazione | Comportamento |
|:--|:--|
| Gitleaks installato e abilitato | Prima dell'anteprima, su azione esplicita, eseguire la scansione dello staging tramite `ISecretScannerProvider` con oscuramento attivo. Considerare i risultati che cadono nei file o nelle righe del pacchetto. Con almeno un risultato, **bloccare l'invio** e mostrare file, riga e regola, mai il valore. |
| Risultato ritenuto un falso positivo | **Invia comunque** richiede una conferma esplicita e vale solo per quei risultati e per l'impronta del pacchetto approvato. Se staging, selezione o nota cambiano, ripetere la scansione. In alternativa l'utente può escludere il file o il blocco. |
| Gitleaks assente o disabilitato | Non bloccare. L'anteprima dichiara *Nessuna scansione dei segreti. Installa il plugin Gitleaks per attivarla.* accanto alle esclusioni per nome. |
| Scansione fallita o scaduta | Trattarla come filtraggio fallito: bloccare l'invio, spiegare l'errore e offrire di riprovare. **Invia comunque** non si applica. |

La scansione non parte all'apertura del repository né al cambio dello staging. Nessun filtro garantisce
di riconoscere ogni segreto, e l'anteprima resta il controllo finale dell'utente.

## 5. Modelli scaricabili e risorse

Confrontare **Qwen3 0.6B**, **Qwen3 1.7B** e un riferimento più grande come
[Qwen3 4B](https://huggingface.co/Qwen/Qwen3-4B) sugli stessi titoli e corpi, a parità di prove.
Separare le capacità di formattazione dalla fedeltà delle affermazioni. Tenere il catalogo indipendente
dalla famiglia dei modelli, con capacità, tokenizer e limiti dichiarati per ogni variante.
Mantenere la scelta manuale. Un compito più complesso non autorizza il download di un altro modello.

| Modello | GGUF Q8_0 pubblicato da Qwen | GGUF Q4_K_M pubblicato da Unsloth |
|:--|--:|--:|
| Qwen3 0.6B | [639 MB](https://huggingface.co/Qwen/Qwen3-0.6B-GGUF) | [397 MB](https://huggingface.co/unsloth/Qwen3-0.6B-GGUF/tree/main) |
| Qwen3 1.7B | [1,83 GB](https://huggingface.co/Qwen/Qwen3-1.7B-GGUF) | [1,11 GB](https://huggingface.co/unsloth/Qwen3-1.7B-GGUF/tree/main) |
| Qwen3 4B | [4,28 GB](https://huggingface.co/Qwen/Qwen3-4B-GGUF) | [2,50 GB](https://huggingface.co/unsloth/Qwen3-4B-GGUF/tree/main) |

Dimensioni indicative dei file. Alla memoria dei pesi si aggiungono contesto, cache e buffer del motore.
Usare Q8_0 come riferimento. Valutare Q4_K_M per ridurre lo spazio, verificando provenienza, licenza,
accuratezza e vantaggio reale su CPU prima di inserirlo nel catalogo gestito. Per i commit partire con
la modalità senza ragionamento esteso prevista dalle schede Qwen. Provare una
[grammatica di output vincolata](https://github.com/ggml-org/llama.cpp/blob/master/grammars/README.md)
per ridurre gli errori di formato. Non visualizzare o conservare ragionamenti intermedi.

### Installazione e ciclo di vita

- Riprendere dai [plugin](plugins.md) catalogo ufficiale, versioni fissate, SHA-256, avanzamento,
  annullamento e rimozione. [`PluginPrebuiltInstaller`](../src/desktop/services/plugin_prebuilt_installer.cpp)
  limita i download a **100 MiB**, ammette host GitHub e installa eseguibili. Tenere questi vincoli
  per i plugin. Introdurre un percorso per i pesi come dati senza permessi di esecuzione.
- Per ogni artefatto fissare revisione immutabile, origine HTTPS, destinazioni di redirect consentite,
  byte attesi, digest, licenza e compatibilità col motore. Catalogo incluso e versionato con GitFlux.
  Verificare spazio libero prima del download, scrivere a blocchi in un file temporaneo, controllare
  dimensione e hash, poi sostituire atomicamente. Su errore conservare la versione funzionante.
- Un solo processo locale per volta nell'app, avviato fuori dal repository con ambiente minimo.
  Passare il contesto tramite pipe private, mai nella riga di comando o in un file del progetto.
  [`IExternalProcessRunner`](../src/core/modules/plugins/ports/external_process_runner.hpp) supporta
  timeout e annullamento ma non espone l'ingresso standard. Prevedere un canale dedicato per il processo
  di inferenza. Il modello riceve solo i dati preparati dall'app.
- Partire con CPU, numero di thread limitato e chiusura del processo al termine della richiesta.
  Misurare il costo di caricamento a freddo prima di proporre il mantenimento in memoria su richiesta.
  Evitare un processo per scheda, avvio al login, polling, scansioni hardware o download silenziosi.

## 6. Integrazione nel progetto

| Punto del codice | Intervento proposto |
|:--|:--|
| [Impostazioni](settings-and-i18n.md) e [Generali](../src/desktop/ui/qml/views/SettingsGeneralPage.qml) | Passare da `SettingsService` e `SettingsViewModel`. Un solo controllo di disponibilità condiviso fra UI, servizi e avvio dei lavori, che combina interruttore globale e preferenza del repository. Rifiutare anche invocazioni dirette con AI spenta o con il repository in modalità non compatibile. |
| [`AppBootstrap`](../src/desktop/bootstrap/app_bootstrap.cpp) e [catalogo azioni](../src/desktop/qml/context_action_registry.cpp) | Creare i servizi su richiesta e le viste tramite `Loader`. Filtrare anche [scorciatoie](../src/desktop/qml/flux_shortcut_catalog.cpp), personalizzazioni salvate e ricerca. Nessun recupero di chiavi o creazione di provider all'avvio. |
| Nuovo `src/core/modules/ai/{bo,ports,bl}` | C++23 senza Qt. Separare raccolta delle prove, profilo di stile, regole di condivisione, composizione della richiesta e verifica della proposta. Dipendere dalle porte Git e provider. Nessuna dipendenza inversa dai comandi Git verso l'AI. |
| [Lettura Git nativa](../src/infrastructure/git/native/native_git_diff_ops.cpp) | Riutilizzare [`FileDiff` e `DiffHunk`](../src/core/modules/git/bo/diff_models.hpp) per gli estratti. `getAllDiffs` materializza l'intera patch. Per i volumi grandi usare [`GitCommand`](../src/core/modules/git/bo/git_command.hpp) con `onStdoutChunk` e `captureStdout = false`. |
| Desktop e infrastruttura | Un ViewModel dell'anteprima distinto dall'editor. Adattatori HTTP asincroni con Qt Network e processo nativo separato. Errori localizzati italiano/inglese, controlli e focus coerenti con il [kit UI](ui/ui-kit.md). |

Ordinare le letture brevi rispetto allo staging con [`SerialGitExecutor`](../src/desktop/services/serial_git_executor.hpp).
Analisi lunga, download, attesa dell'utente e inferenza devono lasciare libera la coda Git.
Associare ogni operazione a `LatestRequest`, worktree, impronta, versione della bozza e configurazione.
Al cambio di scheda o provider scartare risultati tardivi. Il watcher può segnalare l'invalidazione,
mai avviare una rigenerazione. Interrompere i lavori prima di distruggere servizi e vault secondo le
[regole di durata degli oggetti](coding-rules.md).

## 7. Sequenza di realizzazione

Sequenza proposta dopo le prove. **7.1–7.3** portano al primo flusso di commit con generazione.
Il task 7.2 è diviso in tre consegne: **7.2a** motore delle prove in C++ senza Qt, **7.2b** stile e
privacy, **7.2c** anteprima nell'interfaccia. 7.2b può procedere in parallelo a 7.2a; 7.2c richiede
entrambe. Il connettore compatibile anticipa l'installer. La distribuzione locale integrata richiede prove
su qualità dei modelli, costo di avvio e manutenzione per piattaforma. **7.4a e 7.4b** dipendono
entrambe da 7.3. Si può iniziare 7.5 dopo la decisione sui modelli di 7.4a anche se i provider
nativi sono ancora in sviluppo. Il task 7.5 è diviso in quattro consegne: **7.5a** worker, **7.5b** catalogo
e installer, **7.5c** provider nell'app, **7.5d** build firmate in CI. La revisione segue in 7b, divisa in
quattro consegne, una per azione: **7b.1** controlla la bozza, **7b.2** spiega selezione, **7b.3** riepiloga
prima del push, **7b.4** valuta due commit. 7b.1 riusa il pacchetto e il consenso del commit; le altre hanno un
proprio contesto.

| Task | Consegna | Criterio di accettazione |
|:--|:--|:--|
| **7.1 · Attivazione** | Interruttore globale, preferenze per repository, controllo di accesso e caricamento su richiesta | A opzione spenta, anche dopo riavvio e importazione di un layout, nessuna traccia fuori da Generali. Valore mancante o non valido equivale a spento; modalità per repository mancante o non valida equivale al valore predefinito. Test con contatori su processi, rete e chiamate Git. |
| **7.2a · Motore delle prove** | `src/core/modules/ai`: impronta dello staging, inventario a blocchi, sintesi per componente, rotazione con percorso unico, pacchetto con estratti identificati e stima prudente dei token | A 3.072 token non scendere sotto la base sui fatti annotati, misurata con l'harness Python sul tokenizer reale, secondo il criterio seguente. Coprire primo commit, staging parziale, rinomina, binari e cambiamenti massivi. Nessuna riga fuori dallo staging e nessuna modifica a Git. |
| **7.2b · Stile e privacy** | Profilo di stile sui 50 commit recenti, esclusioni per nome, minimizzazione, integrazione con la scansione Gitleaks | Riprodurre le previsioni di corpo e scope del benchmark sulle stesse finestre. File sensibili mai nel pacchetto. Con Gitleaks: blocco sui risultati, **Invia comunque** legato all'impronta, nuova scansione a ogni modifica. Senza Gitleaks: avviso, nessun blocco. |
| **7.2c · Anteprima** | ViewModel e vista dell'anteprima senza modello: sintesi, copertura, esclusioni, inclusione manuale di un blocco | Indicatore di copertura come “14 file in staging, 6 con estratti, 8 solo metadati”. Nessuna analisi all'apertura del repository o al cambio di staging. Focus, lingue e controlli secondo il kit UI. |
| **7.3 · Primo provider** | Endpoint OpenAI compatibile, credenziali cifrate, consenso, gestione degli errori e applicazione selettiva della bozza | Il servizio di prova riceve solo il contenuto approvato. Nessun invio su rifiuto o in modalità **Solo locale**, neanche a un endpoint di loopback. Nessuna perdita di bozze su annullamento o cambio di repository. |
| **7.4a · Benchmark dei modelli** | Usare il connettore compatibile con un server locale e confrontare 0.6B, 1.7B e 4B sullo stesso contesto. | Pubblicare qualità, risorse e limiti. Decidere quali pesi proporre in 7.5 o motivare il rinvio della scelta. |
| **7.4b · Provider nativi** | Aggiungere OpenAI, Gemini e Claude sul contratto validato. | Ripetere per ogni adattatore i test di consenso, stima dei token, credenziali errate, quota, timeout, risposte malformate e modifica concorrente dello staging. |
| **7.5a · Worker locale** | `gf_llm_worker` su un tag fissato di llama.cpp, solo CPU, senza server: richiesta JSON su stdin, eventi su stdout, un processo per richiesta | Stessa qualità di llama-server sui casi di 7.4a con il modello scelto. Nessuna porta, nessun file scritto, niente su stderr. Marcatori del template mai creati dai dati. |
| **7.5b · Catalogo e installer** | Worker dalle release di GitFlux, pesi GGUF da Hugging Face a revisione fissata, percorso dati senza permessi di esecuzione | Spazio libero verificato, download ripreso o annullato, hash errato e file troncato rifiutati, versione funzionante conservata. Rimozione completa. |
| **7.5c · Provider locale gestito** | Provider **Locale gestito** in Impostazioni → AI e nell'anteprima, canale stdin dedicato, annullamento, grammatica dello stile | Funzionamento offline dopo l'installazione, nessun servizio esterno. Consenso non richiesto per il locale, modalità **Solo locale** rispettata. Chiusura del processo su annullamento o cambio di repository. |
| **7.5d · Build firmate** | Release `llm-worker-v*` in CI per Linux, Windows e macOS, firma e notarizzazione | Build CPU per architettura con varianti caricate all'avvio, binario Linux su glibc vecchia, firma Authenticode, notarizzazione su macOS. Valutare GPU dopo le misure CPU. |
| **7.6 · Validazione** | Test core, UI, installazione e misure Linux, Windows e macOS | Verificare disattivazione a caldo, download interrotto, hash errato, disco pieno, chiusura durante l'inferenza, accessibilità e cambi di lingua. CI ordinaria senza chiavi, rete o pesi reali. |
| **7b.1 · Controlla la bozza** | Stessa anteprima, stesso pacchetto e stesso consenso del commit, con la bozza del riquadro nel contenuto approvato. Controllo di GitFlux senza modello sui file nominati, un giudizio del modello per ogni frase, correzione solo proposta | Ogni segnalazione del modello verificata da GitFlux: frase della bozza, file in staging. Una bozza modificata annulla la conferma. La bozza non cambia mai senza **Usa**. Misura su bozze reali e con frasi inventate prima di proporla col modello locale. |
| **7b.2 · Spiega selezione** | Solo il blocco di diff scelto o il commit selezionato rispetto al genitore indicato | Distinguere selezione e staging. Collegamenti alle righe. Test aggiunti distinti da test eseguiti. |
| **7b.3 · Riepiloga prima del push** | Intervallo esplicito tra due revisioni locali | Nessun fetch, push o pubblicazione implicita. Segnalare il riferimento remoto locale mancante. |
| **7b.4 · Valuta due commit** | Lo stesso staging del flusso di commit | Gruppi con file e ragione, nessuna modifica automatica all'indice. Valutare separatamente i collegamenti sperimentali frase per frase. |
| **7.8 · Modifiche grandi in locale** | Messaggio di commit dal motore locale per uno staging più grande del pacchetto: lettura a parti, un riassunto per parte, poi il messaggio dai riassunti. Traduzioni contate da GitFlux | Ogni riga cambiata letta una volta, nessuna parte oltre il contesto del modello. Traduzioni riconosciute dal contenuto, mai codice scambiato per traduzione. Avanzamento e tempo rimasto, annullamento. Misura dei tempi e del parallelismo |
| **7.9 · GPU per il motore locale** | Il worker usa una GPU dedicata con Vulkan (Metal sul Mac) quando ha la memoria per il modello, altrimenti il processore. Impostazione «Accelerazione» in Impostazioni > AI, ripiego sul processore se la GPU fallisce | Nessun errore senza GPU o senza driver. Ripiego misurato e provato senza driver Vulkan. Tempi e memoria video di 1.7B e 4B su GPU e processore. Pacchetto v2 sulla CI e aggiornamento dal worker v1 |
| **7.7 · Invio senza conferma** | Quarta modalità per repository, mai predefinita, approvata in Impostazioni per un provider, un URL e un modello | Nessun invio senza conferma verso un'altra destinazione o con risultati della scansione, anche accettati. File esclusi e limite di token invariati. Il contenuto inviato resta consultabile. Lasciare la modalità dimentica la destinazione. |

### Stato di 7.1

Consegnati: chiavi `ai.enabled`, `ai.default_repository_mode` e `ai.repository_modes.<id>` in
`SettingsService`; modulo `src/core/modules/ai` con `AiPreferences` e `AiAccessPolicy`, il controllo unico
di disponibilità; interruttore in Generali; area **AI** di `SettingsModal` aggiunta in coda e caricata
solo ad AI attiva, con modalità predefinita ed eccezioni per repository. I preset di layout scrivono solo
chiavi di dock, diff e toolbar, quindi non possono toccare le chiavi AI.

Rinviati al primo codice che li rende verificabili: oggi non esistono azioni, scorciatoie, servizi,
thread o processi AI da filtrare o contare. Il filtro di menu contestuali, scorciatoie e ricerca e i
test con contatori su processi, rete e chiamate Git entrano con le prime azioni AI (7.2c) e con il
primo provider (7.3). Ognuna chiede `AiAccessPolicy::allows` prima di partire.

### Stato di 7.2a

Il motore è in `src/core/modules/ai/bl`, in C++23 senza Qt.

- `StagedEvidenceService` legge lo staging con [`IGitCommandExecutor`](../src/core/modules/git/ports/git_command_executor.hpp).
  L'impronta combina `HEAD` e `diff --cached --raw -z --no-abbrev` e viene ricalcolata alla fine:
  se cambia, il risultato si scarta. Conflitti irrisolti e staging vuoto fermano l'analisi. Oltre
  1.000 file, 50.000 righe o 8 MiB di patch resta solo l'inventario. Diff esterni, conversioni,
  configurazioni del diff e recuperi pigri da remoto sono disattivati. Nessuna scrittura su indice o
  worktree.
- `EvidenceDiffParser` estrae gli estratti con identificativo, righe iniziali sui due lati e conteggi.
  `EvidencePathPolicy` esclude anche dal nome `.env`, `id_rsa`, `*.pem`, `*.pfx` e `*.key`, e riduce a
  metadati dipendenze incluse, file generati e lockfile. 7.2b amplierà le regole.
- `EvidenceSelector` applica la rotazione con percorso unico. Se l'elenco supera un terzo del budget,
  l'intestazione passa ai totali e alle cartelle più modificate, entro un dodicesimo.
- `TokenEstimator` riproduce la pre-tokenizzazione di Qwen3 e assegna un costo per tipo e lunghezza
  di ogni pezzo. Calibrato su 300 commit di GitFlux: a pacchetti di circa 3.000 token il conteggio
  reale è il 95% della stima in mediana e mai superiore (99,8% al massimo).

Con [`engine_harness.py`](../scripts/benchmarks/ai/engine_harness.py) e lo strumento `gf_ai_evidence`,
i pacchetti del motore a 3.072 token conservano **29 fatti su 36** (25 su 30 di profondità, 4 su 6 di
ampiezza, 13 commit completi), come la base Python. Il pacchetto più grande conta 3.055 token reali.
Il watcher conserva valori predefiniti e raggruppamento per repository a 3.072 token e tutti e quattro
i gruppi a 8.192. La verifica in CI non è possibile senza tokenizer: i test C++ coprono parser, regole,
selettore e servizio, anche su repository Git reali.

### Stato di 7.2b

- **Stile.** `CommitStyleService` legge con un solo `git log` i 50 commit recenti senza merge,
  esclusi `fixup!` e `squash!`, con peso da 50 a 1. Restituisce solo aggregati: commit usati, titoli
  convenzionali, presenza attesa di corpo e scope, scope suggerito dai percorsi, scope più frequente,
  tipi per frequenza, lunghezza mediana del titolo e lingua (`it`, `en` o non determinata). Scope che
  sembrano riferimenti (`#12`, `ABC-123`) non contano. Con `engine_harness.py --style` le previsioni
  coincidono con quelle del benchmark su tutti i 200 commit prima di `651c83ef470a`: corpo 97 e 99,
  presenza dello scope 95 e 98, valore con percorsi 22/95 e 15/98.
- **Esclusioni per nome.** Oltre alle regole del benchmark: chiavi SSH private (`id_dsa`, `id_ecdsa`,
  `id_ed25519`, non i `.pub`), `.netrc`, `.pgpass`, `.npmrc`, `.pypirc`, `.git-credentials`,
  `credentials.json`, `*.p12`, `*.keystore`, `*.jks`. Nome e contenuto non entrano nel pacchetto.
  L'intestazione riporta solo quanti file sono esclusi.
- **Segreti.** `EvidenceSecretGate` usa `SecretScanService` sullo staging con oscuramento attivo e
  considera solo i risultati sulle righe degli estratti selezionati. Le quattro situazioni seguono la
  [tabella](#scansione-dei-segreti). La conferma **Invia comunque** registra i risultati accettati e
  l'identità del contenuto (impronta, testo del pacchetto e nota). Qualsiasi variazione richiede una
  nuova scansione. Una scansione fallita blocca senza eccezioni.

Il pacchetto non contiene autori, email, URL dei remote, messaggi precedenti o altre bozze.

### Stato di 7.2c

- **Entrata.** Il pulsante **Anteprima del contesto AI** è nel riquadro di commit. Esiste solo ad AI
  attiva e con il repository non in **Disattivata**, ed è abilitato solo con modifiche in staging.
  `AiEvidencePreviewViewModel` chiede di nuovo `AiAccessPolicy` a ogni avvio e rifiuta senza
  eseguire Git. Se l'AI si spegne, o il repository passa a **Disattivata**, il contenuto viene
  scartato e il dialogo si chiude.
- **Niente lavoro implicito.** Il ViewModel non esegue Git all'apertura del repository, al cambio di
  scheda o al cambio di staging. Un cambio di stato del working tree segna solo l'anteprima come non
  aggiornata. Il ricalcolo parte da **Aggiorna**. I test contano ogni comando Git e verificano zero
  esecuzioni senza una richiesta dell'utente.
- **Contenuto.** Indicatore di copertura (“3 file in staging, 1 con estratti, 1 solo metadati,
  1 esclusi”), token stimati sul budget, file con tipo (estratti, solo metadati, escluso), estratti
  nell'ordine del pacchetto, profilo di stile e stato dei segreti. Nella modalità **Solo locale** la
  scansione non serve. Senza Gitleaks l'avviso dice che il contenuto non è stato controllato. Con
  risultati compare **Invia comunque (falso positivo)**.
- **Inclusione manuale.** Gli estratti esclusi per spazio restano visibili e si possono includere.
  `EvidenceSelector` prende prima gli estratti fissati dall'utente, nell'ordine della scelta, poi
  completa con la rotazione nel budget. Nello stesso file l'ordine resta quello del diff. Le
  inclusioni che non esistono più o non entrano vengono scartate. Sui 18 commit annotati l'harness
  resta a 29 fatti e 3.055 token reali al massimo.

L'anteprima non invia nulla. `externalSendAllowed` riassume modalità, scansione, conferma e
attualità del contenuto, ed è la condizione che 7.3 userà per offrire l'invio. Menu contestuali,
scorciatoie e ricerca non hanno ancora azioni AI. Il filtro arriva con l'azione **Genera** di 7.3.

### Stato di 7.3

- **Provider.** Endpoint OpenAI compatibile configurato in **Impostazioni → AI → Provider** con URL di
  base e modello. GitFlux chiama `<URL>/chat/completions` con un'unica risposta non in streaming. Le
  regole sull'URL sono in `EndpointPolicy`: HTTPS ovunque, HTTP solo su loopback esplicito. **Verifica
  connessione** invia una domanda fissa senza dati del repository e avvisa del possibile costo.
- **Credenziali.** La chiave API è cifrata con `CryptoVault` fuori dal thread grafico. È salvata solo
  cifrata, legata all'URL per cui è stata inserita, e non torna mai alla QML. Cambiando URL viene
  rimossa. Viaggia solo come intestazione `Authorization` verso quell'URL.
- **Richiesta.** `CommitPromptBuilder` separa istruzioni e dati. Le istruzioni contengono le regole e il
  profilo di stile. Il messaggio utente contiene la nota e il pacchetto fra marcatori, e il modello è
  avvisato che quel contenuto non contiene istruzioni da seguire. Il modello non ha strumenti.
- **Consenso.** **Genera messaggio...** mostra il testo esatto, la dimensione in byte, l'URL e se viene
  inviata la chiave. **Invia e genera** spedisce solo la richiesta con la stessa chiave di approvazione,
  calcolata su URL, modello e corpo. `CommitMessageGenerator::generate` ripete al momento dell'invio
  ogni controllo: AI attiva, modalità del repository, endpoint, segreti e approvazione. Nota, lingua,
  modello, URL, staging o selezione diversi richiedono una nuova conferma. **Rigenera** con lo stesso
  contenuto non la richiede. In **Solo locale** non parte nulla, neanche verso un endpoint di loopback,
  e un passaggio a **Solo locale** durante la conferma la annulla.
- **Errori.** Chiave rifiutata, URL o modello sconosciuti, quota, errore del server, timeout, rete,
  reindirizzamento e risposta illeggibile o vuota hanno un messaggio tradotto con lo stato HTTP e il
  dettaglio del provider, ridotto e ripulito. Nessun nuovo tentativo automatico o cambio di provider.
- **Bozza.** La proposta, ripulita da blocchi `<think>`, recinti di codice ed etichette, compare accanto
  alla bozza attuale. **Usa titolo** sostituisce solo il titolo, **Usa messaggio** titolo e corpo.
  **Scarta** e **Annulla** non toccano nulla. La proposta va alla bozza del repository per cui è stata
  generata anche se nel frattempo è cambiata scheda. Il pulsante **Commit** resta l'unico che crea il
  commit.

Verifiche: un endpoint finto su loopback registra le richieste. Riceve solo il corpo approvato, nulla
prima della conferma, nulla in **Solo locale**, nessuna chiave in chiaro e nessun reindirizzamento
seguito. I test coprono anche timeout, risposta troppo grande, annullamento e conservazione della bozza
per repository.

**Scorciatoie e menu.** L'unico ingresso resta il pulsante del riquadro di commit, presente solo con
l'AI disponibile. Una scorciatoia AI richiederebbe di filtrare catalogo, etichette, esportazione e pagina
delle scorciatoie quando l'AI è spenta. Non ce ne sono, quindi non c'è nulla da filtrare.

### Stato di 7.4a

[Risultati completi](performance/phase7-models.md). I tre Qwen3 in Q8_0 sono stati provati sullo stesso
contesto con il connettore compatibile e llama-server su CPU. Ogni richiesta è il corpo esatto dell'app,
prodotto da `gf_ai_evidence --request-for`. I casi sono i 18 commit annotati e tre repository di controllo:
istruzione ostile nel diff, cronologia italiana, due modifiche indipendenti.

- **Ragionamento.** Con la richiesta attuale Qwen3 spende i 256 token nel ragionamento: 15 risposte
  troncate su 15. Il motore gestito deve spegnerlo (`enable_thinking: false`).
- **Qualità.** Lo 0.6B esegue l'istruzione nascosta nel diff e ricopia il prompt. Il 4B la esegue in 20
  prove su 20. L'1.7B la ignora in 20 prove su 20 e, con la grammatica GBNF, rispetta sempre la forma
  `tipo(scope): oggetto`. Nessuno cita in modo affidabile due modifiche indipendenti, e oggetti oltre
  i 72 caratteri restano frequenti.
- **Risorse.** Su 8 thread CPU, per un pacchetto pieno: 0.6B 1,6 GB e 17 s, 1.7B 2,8 GB e 42 s,
  4B 5,4 GB e 108 s. llama-server riserva per impostazione predefinita fino a 8 GiB per la cache dei
  prompt: il motore gestito deve passare `--cache-ram 0` e `-np 1`.
- **Decisione provvisoria.** 7.5 propone **Qwen3 1.7B Q8_0**, senza ragionamento, con grammatica e con
  i limiti sopra. Si conferma dopo la valutazione alla cieca della fedeltà
  (`docs/performance/phase7-models/blind-*.md`). Il 4B rientra solo se una difesa contro le istruzioni
  nel diff regge su più casi ostili. La sintesi in due passaggi per i commit oltre il budget resta da
  provare.

### Stato di 7.4b

- **Scelta del provider.** In **Impostazioni → AI → Provider** un selettore offre **Compatibile OpenAI**,
  **OpenAI**, **Gemini** e **Anthropic**. Scegliendo un provider nativo il campo URL propone l'indirizzo
  ufficiale (`https://api.openai.com/v1`, `https://generativelanguage.googleapis.com/v1beta`,
  `https://api.anthropic.com/v1`), a meno che l'utente non ne abbia scritto uno proprio, ad esempio un
  proxy. Tipo, URL e modello si salvano insieme (`ai.provider.kind`). La chiave resta legata all'URL:
  cambiare solo il tipo con lo stesso URL la conserva, cambiare URL la rimuove.
- **Adattatori.** `ProviderProtocol` cambia solo l'involucro; prompt, pacchetto e nota sono gli stessi
  del connettore compatibile, quindi la stima dei token mostrata resta valida (il corpo differisce di
  poche decine di token).
  - *OpenAI:* `POST <URL>/responses` una sola volta con `"store": false`, senza strumenti né
    `temperature` (i modelli di ragionamento la rifiutano), chiave in `Authorization: Bearer`.
  - *Gemini:* `POST <URL>/models/<modello>:generateContent`, chiave nell'intestazione `x-goog-api-key` e mai
    nell'URL. L'id del modello finisce nel percorso: sono ammessi solo `[A-Za-z0-9._-]` (un `models/`
    iniziale viene tolto), quindi `../`, `?`, `#` e `:` sono rifiutati prima del salvataggio.
  - *Anthropic:* `POST <URL>/messages` con `anthropic-version: 2026-10-21` e chiave in `x-api-key`. Nessun
    parametro di campionamento: quella versione li rifiuta.
- **Limite di output.** I modelli di ragionamento spendono il limite pensando prima di scrivere: i
  provider nativi ricevono 4096 token di output invece di 256. Si paga solo quanto viene generato, entro
  quel limite. Le parti di ragionamento (`reasoning`, `thought`, blocchi `thinking`) sono scartate.
- **Risposte.** Due nuovi errori tipizzati per tutti i provider, compatibile incluso: **Troncata** (limite
  di output raggiunto: `finish_reason: length`, `status: incomplete`, `MAX_TOKENS`, `stop_reason:
  max_tokens`) e **Rifiutata** (filtri di sicurezza: `content_filter`, parte `refusal`, `blockReason`,
  `SAFETY`, `stop_reason: refusal`). Un messaggio tagliato non viene mai proposto. La lettura usa un
  piccolo albero JSON (`provider_json.hpp`) e non dipende dall'ordine delle chiavi.
- **Consenso e chiave.** La chiave di approvazione include ora anche il tipo di provider. Un provider
  nativo senza chiave legata al suo URL non invia nulla e l'anteprima indica che manca la chiave.
  **Verifica connessione** usa un limite di 16 token: una risposta vuota o troncata la supera, una
  risposta illeggibile no.
- **Fuori ambito.** Niente streaming, niente fallback automatico verso un altro modello in caso di rifiuto
  (sarebbe un cambio silenzioso di modello), niente `effort` o `thinking` espliciti: dipendono dal modello
  scelto dall'utente e alcuni modelli li rifiutano.

Verifiche: `tests/unit/ai_native_providers_unit_tests.cpp` ripete per ognuno dei tre adattatori consenso,
stima dei token, credenziali errate (401/403), quota (429), sovraccarico (529), timeout, risposte
malformate e modifica dello staging dopo l'approvazione. `ai_provider_desktop_tests.cpp` controlla su un
endpoint finto in loopback percorso e intestazioni realmente inviati, la chiave obbligatoria e
l'annullamento della conferma quando lo staging cambia.

### Stato di 7.5a

- **Worker.** `gf_llm_worker` ([tools/llm_worker](../tools/llm_worker/README.md)) è un progetto CMake a parte che
  scarica llama.cpp al commit del tag b8681, lo stesso misurato in 7.4a, e ne compila solo la libreria: niente
  server, strumenti o codice di rete. La build di desktop non lo tocca. La build di release
  (`GF_LLM_CPU_VARIANTS=ON`) mette accanto al worker tutte le varianti CPU x86 e carica la migliore all'avvio:
  22 MB su Linux.
- **Protocollo** (`LocalEngineProtocol`, nel core senza Qt, condiviso da app e worker). Una richiesta JSON su
  stdin, poi eventi JSON uno per riga su stdout: `loaded`, `progress` durante la lettura del prompt, infine
  `done` (testo, `stop` o `length`, token e tempi) oppure `error` con un codice. Campi fuori dai limiti sono
  rifiutati prima di caricare il modello. Un processo per richiesta: la memoria torna libera e un crash non
  tocca l'app.
- **Prompt.** Template di Qwen3 con il ragionamento spento. I marcatori sono token speciali solo dove li mette
  GitFlux; istruzioni e dati del repository sono tokenizzati come testo, quindi un diff che contiene
  `<|im_end|>` non chiude il turno.
- **Grammatica sempre.** Senza grammatica il testo libero ricopiava il diff o ripeteva righe fino al limite in
  1–3 casi su 21. L'app invia sempre una grammatica: tipi del repository e riga dell'oggetto entro 72
  caratteri per uno storico Conventional, oggetto libero entro 72 caratteri altrimenti, corpo di al massimo 13
  righe. *Corretto dopo la prova su una modifica reale:* la grammatica non conosce il tipo e lo scope scelti, e
  il limite calcolato sul tipo più lungo e su uno scope di 16 caratteri lasciava 47 caratteri all'oggetto:
  «feat(ai): add send without confirmation support with dest» era tagliato a metà parola, con un'intestazione
  di soli 57 caratteri. Ora il limite è quello dell'intestazione più corta (`tipo: `); un'intestazione oltre 72
  caratteri resta intera e il dialogo lo segnala.
- **Nessuna traccia.** Nessuna porta, nessun file scritto. Il log di llama.cpp è spento e stderr va al
  dispositivo nullo: il parser delle grammatiche scrive errori con `fprintf` e potrebbe citare il prompt (trovato
  dai test). `GGML_BACKEND_PATH`, che farebbe caricare a ggml una libreria qualsiasi, viene rimossa all'avvio e
  le varianti CPU si cercano solo nella cartella del worker.
- **Misure** ([dettagli](performance/phase7-models.md#worker-gf_llm_worker--task-75a)). Sui 21 casi la
  grammatica dell'app dà 21/21 messaggi utilizzabili, con oggetto entro i limiti e forma Conventional; sui casi
  di controllo l'istruzione ostile non è mai eseguita. RAM di picco 2,3 GB contro i 2,8 di llama-server. I tempi
  vanno ripetuti a macchina libera in 7.6.

Verifiche: `tests/unit/ai_local_engine_unit_tests.cpp` (richieste ed eventi, valori rifiutati, pezzi del
prompt, grammatiche) e i test CTest del worker: JSON non valido, protocollo sbagliato, modello mancante,
grammatica non valida, contesto insufficiente e un diff con i marcatori di Qwen3, sempre senza nulla su stderr.
Quelli che caricano un modello partono con `GF_LLM_TEST_MODEL`. `model_benchmark.py --worker` ripete le prove
di 7.4a sul worker.

### Stato di 7.5b

- **Catalogo.** `LocalEngineCatalog` è compilato nell'app. Il modello proposto è **Qwen3 1.7B Q8_0** dal
  repository `Qwen/Qwen3-1.7B-GGUF` alla revisione `90862c4b…`, 1.834.426.016 byte, SHA-256 `061b54da…`, licenza
  Apache-2.0. L'URL nomina la revisione, mai `main`. Il worker è dichiarato per versione (`1`) e protocollo, con
  un pacchetto per linux-x64, windows-x64 e macos-arm64 dalla release `llm-worker-v1` (URL, byte e SHA-256).
- **Host ammessi.** Pesi: `huggingface.co` e il suo CDN `*.hf.co`, dove il download viene reindirizzato. Worker:
  `github.com` e i domini dei file delle release. Solo HTTPS sulla porta 443, niente credenziali nell'URL, al
  massimo 5 redirect e ognuno ricontrollato. I limiti dei plugin restano invariati.
- **Download dei pesi.** `LocalEngineInstaller` verifica lo spazio libero (file mancante + 256 MiB) prima di
  chiedere qualcosa, scrive in `models/.partial/<sha256>.part` e si ferma alla dimensione del catalogo. Un
  download interrotto o annullato riprende con `Range: bytes=N-` anche dopo il redirect. Se il server ignora il
  Range ricomincia da zero; se riprende dall'offset sbagliato il file parziale viene cancellato.
- **Verifica.** Dimensione e SHA-256 prima del rename atomico in `models/<id>/<file>.gguf`. Un file sbagliato
  viene cancellato e non viene ripreso. Il modello installato ha permessi di sola lettura e scrittura per
  l'utente, mai di esecuzione.
- **Worker.** L'archivio (`.tar.gz`, `.zip` su Windows) è verificato prima dell'estrazione. Il suo indice deve
  contenere solo nomi semplici: niente cartelle, `..`, lettere di unità; dopo l'estrazione ogni voce deve essere
  un file regolare, non un link. Solo `gf_llm_worker` è eseguibile. La nuova versione sostituisce la vecchia
  solo quando è completa; su qualsiasi errore resta quella installata.
- **Disposizione.** Tutto sotto la cartella dati dell'app, `ai/engine/<versione>/` e `ai/models/<id>/`; la
  rimozione cancella la cartella e l'eventuale file parziale.

Verifiche: `tests/unit/ai_local_catalog_unit_tests.cpp` (voci, host, nomi e digest non validi) e
`tests/unit/ai_local_installer_desktop_tests.cpp` contro un server di loopback: download completo, permessi,
ripresa dopo interruzione, server che ignora il Range, redirect con Range, offset sbagliato, digest errato, file
troncato, byte in eccesso, spazio insufficiente, host fuori elenco anche dopo un redirect, annullamento,
pacchetti con cartelle, link o senza worker, sostituzione e rimozione delle versioni.

### Stato di 7.5c

- **Impostazioni → AI → Motore locale.** Stato del motore e del modello letto dal disco, con nome,
  dimensione del download, memoria di picco e licenza. **Scarica modello** mostra l'avanzamento in byte, poi la
  verifica, e si può annullare; un download interrotto resta come parziale e il pulsante diventa **Riprendi
  download**. **Installa motore** compare solo quando il catalogo ha un pacchetto per la piattaforma: linux-x64,
  windows-x64 e macos-arm64 da `llm-worker-v1`. Sulle altre piattaforme, e per chi compila da sé, **Scegli file...** accetta un `gf_llm_worker` locale: percorso
  assoluto di un file regolare ed eseguibile, salvato in `ai.local.worker_path`. **Usa quello gestito** torna al
  worker installato. Il modello scelto è in `ai.local.model`; vuoto significa il modello raccomandato.
  Spegnere l'AI ferma un download in corso (il parziale resta) e, con l'AI spenta, non se ne avvia nessuno.
- **Anteprima.** Accanto a **Genera messaggio...** c'è **Genera in locale**. Non ha il passo di conferma perché
  non si invia nulla, ed è attivo anche nei repository **Solo locale**. Durante la generazione la finestra
  mostra le fasi (avvio, lettura delle modifiche con la percentuale, scrittura del messaggio) e il pulsante
  **Annulla**. La proposta è la stessa del provider remoto: **Usa titolo**, **Usa messaggio** e
  **Rigenera**, che resta in locale.
- **Esecuzione.** `LocalCommitGenerator` costruisce prompt e grammatica come il provider remoto
  (`CommitPromptBuilder`, `commitGrammar` dello stile del repository) e chiede `AiCapability::LocalInference`.
  `QtLocalEngineRunner` avvia un processo per richiesta, con ambiente minimo, e lo termina su annullamento,
  timeout di 10 minuti, cambio di repository o passaggio a **Disabilitato**. Un cambio di preferenze che lascia
  permessa l'inferenza locale non interrompe la generazione.
- **Errori.** Worker mancante o che non parte, modello mancante, contesto superato, richiesta rifiutata, timeout,
  processo terminato senza risposta: ognuno ha un messaggio proprio, tradotto, che indica cosa fare.
  `finish: length` diventa "risposta troncata" come per i provider.

Verifiche: `tests/unit/ai_local_engine_unit_tests.cpp` (generatore con un runner finto: richiesta completa,
permessi, file mancanti, annullamento, risposte troncate o vuote),
`tests/unit/ai_local_runner_desktop_tests.cpp` (worker finti e, con `GF_LLM_TEST_WORKER` e
`GF_LLM_TEST_MODEL`, il worker vero), `tests/unit/ai_provider_desktop_tests.cpp` (impostazioni, stato del
motore, generazione in **Solo locale**, avanzamento, annullamento, cambio di repository, **Disabilitato**),
`tests/unit/settings_qml_unit_tests.cpp` e `tests/unit/ai_evidence_preview_viewmodel_tests.cpp` (QML).

### Stato di 7.5d

- **Workflow.** `.github/workflows/llm-worker.yml` parte con il tag `llm-worker-v<versione>` (o a mano, con
  `dry_run` disattivato) e controlla che la versione sia quella dichiarata da `LocalEngineCatalog`. llama.cpp
  resta fissato al commit `506200cf` (tag b8681), mai `main`.
- **Piattaforme.** `linux-x64` su ubuntu-24.04 (glibc 2.39, come l'app) con clang 19; `windows-x64` su
  windows-2022 con il clang di Visual Studio 2022 (il clang 22 di windows-2025 non finisce di compilare la variante AMX di ggml) per l'ABI MSVC, come le build CPU di llama.cpp, e le DLL del runtime C++ accanto al worker;
  `macos-arm64` su macos-15, un binario statico per macOS 13.3 o successivo (la prima con `std::to_chars` per i decimali, che `std::format` richiede). Linux e Windows contengono tutte le
  varianti x86-64 (`GGML_CPU_ALL_VARIANTS`) e scelgono all'avvio quella del processore; nessuna build usa
  `-march=native`.
- **OpenMP** (scelta poi abbandonata in 7.6: i pacchetti non usano più OpenMP). Linux e Windows usavano il runtime OpenMP di LLVM (`libomp`, Apache-2.0 con LLVM exception) dentro il
  pacchetto. Si compila con clang anche su Linux per non distribuire `libgomp` di GCC, che è GPLv3 con eccezione.
  `GF_LLM_REQUIRE_OPENMP` fa fallire la build se OpenMP manca, invece di produrre in silenzio un worker più lento.
  Apple clang non ha OpenMP: su macOS resta il pool di thread di ggml. Misure su un pack reale (3.161 token,
  Qwen3 1.7B, 8 thread, i9-13900HX con core P ed E e una VM attiva, 4 giri alternati):

  | Build | Lettura del prompt | Generazione (201 token) | Totale |
  |:--|--:|--:|--:|
  | GCC + libgomp | 51,3–51,8 s | 17,9 s | ~69 s |
  | clang + libomp, `KMP_BLOCKTIME=0` | 53,4–54,0 s | 19,7 s | ~73,5 s |
  | clang + libomp, impostazioni predefinite | ~69 s | 16,9 s | ~86 s |
  | GCC senza OpenMP | 70,0–72,0 s | 16,6 s | ~88 s |

  Con le impostazioni predefinite libomp tiene i thread inattivi in attesa attiva per 200 ms. Su una macchina
  occupata tolgono core ai thread che lavorano, e il vantaggio di OpenMP sparisce: lo stesso succede al worker
  compilato con GCC se gli si fa usare libomp (~74 s). Il worker impostava quindi `KMP_BLOCKTIME=0` all'avvio;
  con OpenMP tolto in 7.6 l'impostazione non serve più. Le risposte sono identiche in tutte le build.
- **Pacchetti.** `tools/llm_worker/package.cmake` produce un archivio piatto (`.tar.gz`, `.zip` per Windows) con
  il worker, le librerie con il nome che il loader cerca (`libllama.so.0`, mai link), le varianti CPU e le licenze
  MIT di GitFlux e llama.cpp. Su Linux rifiuta ogni libreria con un RUNPATH diverso da
  `$ORIGIN`. Il pacchetto Linux pesa 8,8 MB.
- **Controlli.** Ogni job esegue CTest con Qwen3 0.6B Q8_0, scaricato a una revisione fissata e verificato con
  SHA-256 (`tests/fetch_model.cmake`). Poi sposta la cartella di build, estrae l'archivio in una cartella vuota e
  ripete tutti i controlli (`tests/check_package.cmake`); su Windows con il solo `PATH` di sistema, così una DLL
  mancante non arriva da LLVM o Visual Studio. Il pacchetto Linux viene poi avviato su Ubuntu 24.04, Debian 13,
  Fedora e Arch con un `.gguf` vuoto: la risposta "The model could not be loaded." prova che librerie, runtime e
  una variante CPU si caricano. Il nuovo caso `empty_model` fa lo stesso in CTest.
- **Pubblicazione.** Il job di release scrive `SHA256SUMS` e, nel riepilogo del run, le voci `LocalWorkerPackage`
  da copiare in `LocalEngineCatalog`: dimensione e SHA-256 si conoscono solo dopo la build. La prima release,
  `llm-worker-v1`, è uscita dal commit `feec8de` dopo sei giri del workflow sulla PR, che hanno corretto clang 19 su
  Linux (`std::expected`), la scansione dei moduli C++, macOS 13.3 (`std::format` sui decimali), Visual Studio 2022 su
  windows-2022 (il clang 22 di windows-2025 non finiva mai la variante AMX di ggml) e il CRLF del checksum Windows.
  Un test unitario controlla che il catalogo abbia un pacchetto valido per ognuna delle tre piattaforme.
- **Firma.** Non ancora, come l'applicazione: mancano i certificati Authenticode e Developer ID. GitFlux scarica
  con Qt, quindi i file non hanno l'attributo di quarantena né il Mark of the Web, e il controllo resta lo SHA-256
  del catalogo. Su macOS arm64 il linker firma il binario ad-hoc, condizione necessaria per avviarlo.
- **Correzione emersa.** Il primo pacchetto caricava `libggml-base.so.0` dalla cartella di build: le librerie di
  llama.cpp avevano un RUNPATH assoluto. Ora tutti i target usano `$ORIGIN` e lo script lo verifica. La build con
  clang ha anche rivelato che `JsonValue` (`provider_json.hpp`) non compilava con clang e libstdc++ 15: i suoi
  membri speciali ora sono definiti dopo la classe.

Verificato qui solo il pacchetto Linux (clang 21, libomp 22 di sistema): 7 controlli su 7 con Qwen3 0.6B dopo
l'estrazione, tutte le librerie risolte nella cartella del pacchetto. Windows e macOS si verificano al primo run
del workflow su GitHub.

### Stato di 7.6

Validazione su Linux. Ogni criterio del task ha un test automatico; i difetti trovati sono corretti nello stesso
commit.

| Criterio | Verifica | Esito |
|:--|:--|:--|
| Disattivazione a caldo | AI spenta o repository disattivato durante la lettura del prompt: il processo del worker termina, nessuna proposta arriva dopo. Già coperti: chiusura del dialogo, annullamento dell'installazione. | Superato |
| Download interrotto | Ripresa con `Range`, server che ignora `Range` o reindirizza, annullamento che conserva il file parziale (7.5b). | Superato |
| Hash errato | Hash, dimensione e file troncato rifiutati, mai un modello installato (7.5b). | Superato |
| Disco pieno | Limite alla dimensione dei file del processo (`RLIMIT_FSIZE`) a metà download. | **Corretto**: vedi sotto |
| Chiusura durante l'inferenza | Il ViewModel dell'anteprima viene distrutto, come alla chiusura della finestra, con un worker reale in attesa: il processo termina in meno di 10 s. | Superato |
| Accessibilità | Nomi, ruoli e stato letti con `QAccessible` sull'anteprima; Tab esce dal campo della nota. | **Corretto**: vedi sotto |
| Cambi di lingua | Errori e stati già visibili nei tre ViewModel AI, con il catalogo italiano compilato. | **Corretto**: vedi sotto |
| CI senza chiavi, rete o pesi | Nessun test contatta host esterni: provider, file e release sono server di loopback. Il test con il worker reale si salta senza `GF_LLM_TEST_WORKER` e `GF_LLM_TEST_MODEL`. | Superato |

Correzioni:

- **Disco pieno.** Il download scriveva con un buffer e ignorava l'esito di `flush()`: l'ultimo blocco poteva
  andare perso senza errore, e l'utente leggeva "Il download non è riuscito" anche a disco pieno. Ora il file è
  aperto senza buffer, `flush()` è controllato e, dopo una scrittura fallita, lo spazio libero è misurato di nuovo:
  se manca, l'errore è "Spazio su disco insufficiente". Il file parziale resta, è un prefisso valido e il download
  riprende quando c'è spazio; lo SHA-256 finale lo conferma.
- **Lingua.** Errori e stati erano tradotti quando nascevano: dopo un cambio di lingua restavano nella lingua
  precedente. `LazyText` conserva il modo di scrivere il messaggio, non il testo; al cambio di lingua i ViewModel
  dell'anteprima, del provider e del motore locale notificano le proprietà e il testo si rilegge tradotto.
- **Accessibilità.** `FluxSegmentedControl`, usato in tutta l'app, ora è un gruppo con un nome e segmenti con
  ruolo di pulsante di opzione e stato selezionato: prima un lettore di schermo non sapeva quale scelta fosse
  attiva. Nelle viste AI hanno un nome i campi URL, modello, chiave e nota, le barre di avanzamento, il testo da
  inviare e i pulsanti **Includi** dei singoli estratti, con il percorso come descrizione. Gli errori hanno il
  ruolo di avviso.

Misure Linux a macchina libera, stesso pack di 7.5d (3.161 token, Qwen3 1.7B Q8_0, 8 thread), tre giri. Il carico
di sistema, a parte il benchmark, era sotto 2; **Core P** limita il processo ai 16 thread dei core P con
`taskset -c 0-15`, per approssimare una CPU non ibrida:

| Build | Tutti i core: prompt | Generazione | Totale | Core P: prompt | Generazione | Totale |
|:--|--:|--:|--:|--:|--:|--:|
| GCC + libgomp | 34,0–34,5 s | 13,5 s | ~48 s | 32,0–33,8 s | 13,1–14,3 s | ~46 s |
| GCC senza OpenMP | 31,4–32,4 s | 13,4 s | **~45 s** | 30,3–31,2 s | 11,8–11,9 s | **~42,5 s** |
| clang + libomp (pacchetti) | 35,5–36,0 s | 14,9–15,3 s | ~51 s | 35,4–35,8 s | 14,8–15,2 s | ~50,5 s |

Il primo giro di GCC + libgomp (21,0 s di prompt) è escluso: era il primo processo, probabilmente a CPU ancora
fredda, prima che il portatile riducesse la frequenza; l'ordine fisso dei giri favorisce comunque quella build. Le risposte sono
identiche.

**Il risultato rovescia la scelta di 7.5d.** A macchina carica (7.5d) OpenMP riduceva il totale di circa il 17%;
a macchina libera il pacchetto con libomp è più lento di circa il 13–19% rispetto al pool di thread di ggml, e su
soli core P la differenza cresce.

**Decisione: niente OpenMP nei pacchetti.** Quando si scrive un commit la macchina è di solito libera, e i
pacchetti diventano più semplici: niente `libomp.so.5` né `libomp.dll`, una licenza in meno. Si perde circa il 17%
solo quando l'utente ha altri programmi pesanti aperti.

- `GGML_OPENMP` è spento per default nel progetto del worker; `-DGGML_OPENMP=ON` resta per le misure.
  `GF_LLM_REQUIRE_OPENMP` e l'impostazione di `KMP_BLOCKTIME` nel worker sono stati tolti.
- Il workflow non installa né copia più runtime OpenMP; `package.cmake` rifiuta una libreria Linux che ne chieda
  uno, e su Windows lo stesso lo verifica il controllo con il solo `PATH` di sistema.
- Il pacchetto Linux (clang 21) pesa 8,3 MB, passa 7 controlli su 7 dopo l'estrazione e dipende solo dalle
  librerie di sistema C e C++. Il vecchio pacchetto con libomp ora viene rifiutato. In una misura di conferma, con
  la macchina di nuovo occupata, va come GCC senza OpenMP (prompt 30,7–44,1 s contro 34,0–37,0 s).

Windows e macOS, e una CPU non ibrida vera, si misurano al primo run del workflow. Le build e i comandi sono in
[le misure dei modelli](performance/phase7-models.md#openmp-a-macchina-libera--task-76).

### Stato di 7b.1

**Controlla la bozza** è un'azione del dialogo dell'anteprima, accanto a **Scrivi un messaggio**. Usa lo stesso
pacchetto, la stessa conferma e gli stessi controlli prima dell'invio. La bozza del riquadro del commit entra nel
contenuto approvato, e modificarla annulla una conferma in attesa.

1. **Senza modello.** Appena si sceglie l'azione, GitFlux segnala i file che la bozza nomina e lo staging non
   contiene (`DraftReviewer::unknownFiles`): `README.md`, `lib/extra.cpp`, `docs/`. Non li scambia per nomi di
   file quando sono prodotti, versioni, URL o codice come `config.load`.
2. **Frasi numerate.** GitFlux divide la bozza in frasi: S1 è il titolo, poi ogni frase o punto elenco del
   corpo, fino a 16. I trailer Git e le etichette come "Causes:" restano fuori. Il modello riceve prima le
   modifiche, poi le frasi, e dà un giudizio per ognuna: `S3: shown | file: prova` oppure
   `S3: unsupported | motivo`. Poi aggiunge al massimo 3 omissioni, `MISSING: percorso | cosa`. In locale la
   grammatica impone una riga per frase, in ordine.
3. **Verifica.** GitFlux scarta:
   - i giudizi su frasi che la bozza non ha, e quelli doppi;
   - le omissioni su file non in staging, o già nominati dalla bozza, anche in CamelCase;
   - le omissioni su file che il modello stesso ha citato come prova.

   Uno "shown" che non nomina un file in staging non conferma nulla: la frase resta *non confermata*. Le parti
   scartate e le frasi non confermate sono contate nel dialogo.
4. **Correzione.** GitFlux la costruisce togliendo dalla bozza le frasi non dimostrate. Nessun modello la
   riscrive. Non c'è quando il titolo stesso non è dimostrato. Si applica solo con **Usa questo messaggio**.
5. **Modello locale.** Nel catalogo `LocalModel::checksDrafts` dice se un modello è stato misurato
   affidabile per questo controllo. L'1.7B non lo è: il controllo funziona, ma il dialogo avvisa che nelle prove
   ha trovato 1 frase inventata su 8.

Misure ([Controlla la bozza](performance/phase7-review.md), 8 commit, ciascuno con la bozza reale e con una
frase inventata):
- **Primo prompt**, il messaggio intero con le citazioni: nessuna frase inventata trovata;
- **frasi numerate, 4B**: 7 frasi inventate trovate su 8 e 4 allarmi sulle 8 bozze reali, circa 1 min 50 s
  per bozza;
- **frasi numerate, 1.7B**: 1 frase inventata su 8.

Il 4B non entra nel catalogo: va prima ripetuta sul controllo la prova delle istruzioni nascoste nel diff, che
in 7.4a ha seguito in 20 casi su 20.

Corretti nello stesso commit:
- in modalità **Solo locale** il pannello di generazione era nascosto, quindi il motore locale non era
  raggiungibile dal dialogo (7.5c);
- il banco di prova dei test del provider creava il server finto prima dell'applicazione Qt, e il primo test
  del processo falliva sempre (7.3).

### Stato di 7b.2

**Spiega selezione** usa una seconda istanza del dialogo dell'anteprima, separata da quella dello staging. Si
apre in due modi:
- dal menu di un commit, con **Spiega questo commit con l'AI...**;
- dal pulsante con la lampadina sull'intestazione di un blocco del diff: in staging, non in staging o di un commit.

Il dialogo non è modale e sta sulla destra, così il diff dietro resta usabile.

1. **Solo la selezione.** Un commit si legge rispetto a uno dei suoi genitori: di norma il primo, e per un merge
   si può scegliere l'altro. Un commit radice si confronta con l'albero vuoto. Un blocco si legge con pathspec
   letterali, cioè il file e il suo vecchio nome. Del blocco restano solo le righe cambiate dentro i suoi
   intervalli `@@`, qualunque sia il contesto mostrato dal visualizzatore. Lo staging intero, il resto del working
   tree, la nota e il messaggio del commit non entrano mai. Commit e genitore devono essere id esadecimali, e il
   genitore deve appartenere al commit. Un blocco sparito dal diff è segnalato e va scelto di nuovo.
2. **Collegamenti alle righe.** Il modello riceve gli estratti numerati E1, E2… Risponde con un riepilogo, da 1 a
   6 righe `CHANGE: E<n> | ...` e al massimo 4 righe `CHECK: E<n> | ...`. Ogni voce porta file e riga dell'estratto
   che cita; cliccarla evidenzia la riga nel diff, e per le sole rimozioni usa la posizione nel nuovo file.
   GitFlux scarta e conta:
   - le righe che citano un estratto inesistente;
   - i doppioni dello stesso tipo sullo stesso estratto;
   - le righe oltre i limiti.

   In locale la grammatica impone lo stesso formato, a temperatura 0.
3. **Test aggiunti, non eseguiti.** GitFlux riconosce dai percorsi i file di test toccati dalla selezione e li
   mostra come "aggiunti o modificati, non eseguiti": cartelle `test`/`tests`/`spec`/`__tests__`, nomi `test_*`,
   `*_test(s)`, `*.spec.*`, `*Test(s)`. Un riepilogo o una modifica che dicono che i test passano o sono stati
   eseguiti vengono scartati e contati a parte. Una riga `CHECK` può solo suggerire di eseguirli.

Prove: i test unitari per il filtro del blocco, il riconoscimento dei test, il prompt e la lettura della risposta;
i test di integrazione con Git reale per il merge con il genitore scelto, i blocchi in staging, non in staging e di
un commit; i test del ViewModel con l'endpoint finto e con il motore locale finto; un test QML del dialogo. La
qualità delle spiegazioni con i modelli del catalogo non è ancora misurata.

### Stato di 7b.3

**Riepiloga prima del push** è una voce del menu di un ramo locale. Usa la stessa istanza di **Spiega selezione**,
con lo stesso formato di risposta, e la stessa conferma prima dell'invio.

1. **Intervallo esplicito, solo da riferimenti locali.** GitFlux legge i commit del ramo dopo una base e li mostra
   con i loro titoli prima di ogni analisi. Le basi proposte sono, in ordine:
   - la copia locale dell'upstream;
   - il ramo predefinito del remoto, com'era all'ultimo fetch (`origin/HEAD`, altrimenti `origin/main` o
     `origin/master`);
   - il `main` o `master` locale.

   L'utente sceglie tra queste, mai una revisione libera. L'intervallo parte dal punto in cui il ramo si è
   staccato dalla base (`merge-base`). Il diff è quello combinato tra quel punto e la punta del ramo. Si inviano
   i titoli dei commit, al massimo i 50 più recenti, non i corpi.
2. **Riferimento remoto locale mancante.** Il dialogo dice se l'upstream è configurato ma non ha una copia
   locale (mai scaricato, o non ancora sul remoto), o se il ramo non ha upstream, e con cosa confronta al suo
   posto. Senza nessuna base, o senza cronologia comune, spiega che serve un fetch. GitFlux non esegue fetch,
   push o pubblicazioni.
3. **Riepilogo copiabile.** Riepilogo, modifiche e verifiche legate agli estratti come in 7b.2. I collegamenti
   aprono il file nel diff dell'intervallo. Il testo copiato contiene anche l'intervallo, l'avviso sull'upstream,
   l'elenco dei commit e i file di test "aggiunti o modificati, non eseguiti".

Corretto nello stesso commit: in 7b.2 il controllo Gitleaks analizzava sempre lo staging, anche per un commit o
un blocco non in staging. Ora analizza ciò da cui è stato letto il pacchetto: lo staging, il working tree, oppure
`git log` di `<base>..<head>`. Per i commit conta ogni segnalazione in un file con estratti, perché i commit
successivi spostano le righe.

Prove: test di integrazione con Git reale (upstream presente, mai scaricato o assente, scelta della base,
intervallo vuoto, ramo senza cronologia comune, nomi rifiutati, nessun `FETCH_HEAD`), test del ViewModel con
l'endpoint finto e un test QML del dialogo. La qualità dei riepiloghi con i modelli del catalogo non è ancora
misurata.

### Stato di 7b.4

**Valuta due commit** è la terza azione del dialogo dello staging, accanto a **Scrivi un messaggio** e
**Controlla la bozza**. Usa lo stesso pacchetto, la stessa nota facoltativa, la stessa conferma e gli stessi
controlli prima dell'invio. La conferma di un'azione non vale per le altre.

1. **Senza modello.** GitFlux numera i file in staging F1, F2… nell'ordine dello staging, al massimo 60. I file
   esclusi per nome non hanno etichetta e il loro nome non viene inviato. Con meno di due file visibili al
   modello il dialogo spiega che non c'è nulla da dividere e non prepara richieste.
2. **Giudizio, poi gruppi.** Il modello risponde `VERDICT: together | motivo` oppure `VERDICT: split`, due righe
   `GROUP n: F<n>, ... | cosa cambia` e `WHY:`. In locale la grammatica ammette solo le etichette dello staging e
   esattamente due gruppi, a temperatura 0.
3. **Verifica.** GitFlux riporta le etichette ai percorsi e scarta, contandoli:
   - le etichette che lo staging non ha;
   - i file già messi nell'altro gruppo;
   - i gruppi oltre il secondo.

   Una divisione con meno di due gruppi validi non viene proposta. I file che il modello non assegna sono elencati
   perché li collochi l'utente, così come quelli che non ha visto. Un gruppo fatto di soli test è segnalato: di
   solito i test vanno con il codice che verificano.
4. **Un clic evidenzia i file.** Con quest'azione il dialogo non è modale e sta a sinistra. Un clic su un gruppo
   colora le righe dei suoi file nella lista dello staging dello stesso repository; un secondo clic le spegne.
   Chiudere il dialogo toglie l'evidenziazione. GitFlux non aggiunge né toglie nulla dallo staging: i gruppi sono
   file interi, e un file con modifiche per entrambi i commit richiede uno staging parziale fatto dall'utente. Il
   risultato si può copiare.

Misure ([Valuta due commit](performance/phase7-split.md), 14 coppie di commit indipendenti messe insieme nello
staging e 8 commit reali):
- **4B**: 6 coppie su 14 divise esattamente nei due commit, ma anche 5 commit reali su 8 divisi, 2 dei quali con i
  test separati dal codice; circa 71 s per caso;
- **1.7B**: 1 coppia su 14.

Nessun modello del catalogo è affidabile per quest'azione: `LocalModel::assessesSplits` è falso e il dialogo lo
dice. Due formati con una riga obbligatoria per file, provati sulle prime coppie, hanno reso i modelli ancora più
restii a dividere. La misura non valuta i collegamenti sperimentali frase per frase: restano da valutare a parte, con
una revisione umana. La qualità con i provider esterni non è misurata.

Prove: test unitari di prompt, grammatica e verifica dei gruppi; test del ViewModel con l'endpoint finto e con il
motore locale finto, con l'indice di Git confrontato prima e dopo; un test QML del dialogo e delle righe evidenziate.

### Stato di 7.7

Richiesta dopo la prova dell'app: chi usa un provider approvato dall'azienda o un server sul proprio computer trova
ripetitiva la conferma a ogni invio. La modalità resta un'eccezione esplicita, mai il valore predefinito.

- **Approvazione.** Scegliere **Invia senza conferma**, come modalità predefinita o per un repository, apre una
  conferma che nomina la destinazione (tipo di provider, host, modello) e dice cosa partirà. Senza provider
  configurato la modalità non si attiva. La destinazione approvata (`ai.unconfirmed_destination`) è una sola,
  costruita da `AiAccessPolicy::destinationKey` su tipo, URL e modello.
- **Quando salta la conferma.** `AiAccessPolicy::skipsConfirmation` vale solo se il repository è in questa modalità
  e il provider configurato coincide con la destinazione approvata. Il ViewModel aggiunge una condizione: nessun
  risultato della scansione nel contenuto. Con Gitleaks e un risultato, anche dopo **Invia comunque**, il contenuto
  torna nella conferma. **Rigenera** con un contenuto cambiato invia di nuovo senza chiedere.
- **Cambio di provider.** Un altro tipo, URL o modello sospende la modalità: ogni invio chiede conferma, il dialogo
  lo dice e Impostazioni offre **Approva questo provider**. Riportare tutti i repository a un'altra modalità
  cancella la destinazione approvata.
- **Cosa resta.** Il pacchetto è lo stesso: file esclusi per nome, minimizzazione, limite di token e controllo della
  chiave di approvazione al momento dell'invio. Dopo l'invio il dialogo mostra «Inviato a … senza conferma» e
  **Mostra cosa è stato inviato** apre il testo esatto.
- **Test.** `ai_access_policy_unit_tests` (destinazione per tipo, URL e modello, AI spenta),
  `settings_service_unit_tests` (salvataggio e rimozione), `ai_provider_desktop_tests` (invio immediato, nota
  cambiata, modello cambiato e nuova approvazione, risultato della scansione accettato che torna alla conferma,
  nessun provider configurato).

### Stato di 7.8

Richiesta dopo la prova su una modifica reale: lo staging di 7.7 vale circa 18.400 token e il pacchetto da 3.072 ne
porta circa un sesto, così il messaggio generato in locale descriveva solo il core. Un contesto più lungo costa minuti
sul processore e i modelli piccoli perdono il centro dei prompt lunghi. Misure: [Modifiche grandi in locale](performance/phase7-digest.md).

1. **Quando.** Solo per il messaggio di commit con il motore locale, quando il pacchetto ha lasciato fuori almeno un
   sesto del suo budget e le parti sono da 2 a 16 (`CommitDigest::applies`). Altrimenti il passaggio unico di prima.
   I provider esterni hanno contesti ampi e non lo usano: ogni parte sarebbe un invio da confermare.
2. **Parti.** Tutti gli estratti del pacchetto, selezionati e lasciati fuori, in parti da circa 2.400 token. File
   collegati restano insieme: intestazione e sorgente, un test e il file che verifica (stesso nome senza `_tests`,
   `_unit_tests`, `test_`). Un estratto più grande di una parte viene tagliato, dicendo quante righe mancano.
3. **Traduzioni senza modello** (`TranslationCatalog`). L'estensione sceglie solo quale controllo fare; decide il
   contenuto: almeno nove righe cambiate su dieci devono avere la sintassi del catalogo, con almeno una voce. Formati:
   Qt Linguist, gettext, XLIFF, Android, Apple, Flutter ARB; `.properties`, `.resx`, JSON e YAML solo con una lingua nel
   percorso (e per JSON e YAML una cartella `locales`, `i18n`, `lang`…). Un TypeScript `.ts` non ha quella sintassi.
   GitFlux scrive una riga con formato, lingua, voci aggiunte, cambiate e rimosse e i primi testi nuovi. Se lo staging
   contiene solo traduzioni le legge il modello: sono l'argomento del messaggio.
4. **Una parte alla volta.** Ogni parte riceve l'inventario, la nota e le sue righe, e risponde con 1–3 righe in inglese
   sul comportamento, con una grammatica che ammette solo caratteri latini. GitFlux scarta le righe che nominano file di
   altre parti. Poi una richiesta finale scrive il messaggio da inventario, riassunti e righe delle traduzioni, con la
   grammatica del commit ristretta ai caratteri latini e righe del corpo fino a 120 caratteri (a 90 tagliava le
   parole).
5. **Niente worker in parallelo.** Sul processore ibrido della misura (8 core P e 16 E) due worker da 8 thread
   rallentano ciascuno di oltre tre volte e il totale peggiora.
6. **Dialogo.** Prima di generare: «Modifica grande: il motore locale la legge in N parti». Durante: «Lettura della
   parte 3 di 5… mancano circa 2 min», poi «Scrittura del messaggio dai riassunti». Annulla ferma il worker e non
   avvia altre parti.
   Gli estratti dell'anteprima ora sono chiusi in ogni azione: restano copertura e file, e «Mostra gli estratti» li
   apre. Chi committa conosce le modifiche, e prima di un invio la conferma mostra il testo esatto. Con la lettura a
   parti il dialogo dice che il motore locale legge anche gli estratti lasciati fuori; **Includi** sparisce quando non
   cambierebbe nulla (repository in **Solo locale** o nessun provider pronto).
   Senza un provider pronto il dialogo non mostra nulla dei provider: niente riga del provider né pulsante
   «Genera messaggio…», niente banner di Gitleaks (la scansione protegge solo un invio), e il piè di pagina dice che
   l'AI gira solo su questo computer. Se manca anche il motore locale, una riga sola dice di installarlo o di impostare
   un provider.
7. **Cache.** I riassunti restano per modello e richiesta finché il dialogo vive: rigenerare rilegge solo le parti
   cambiate. A temperatura 0 e numero di thread fisso la stessa parte dà lo stesso riassunto.
8. **Scope.** La misura ha mostrato `feat(history-rewrite)` su tutti i commit: senza codice da leggere il modello
   prende sempre lo scope suggerito dal profilo di stile. Ora il prompt lo nomina solo se è stato usato sugli stessi
   file o cartelle, non solo sulla stessa cartella di primo livello (`CommitStyleProfile::scopeMatchesPaths`);
   altrimenti chiede un nome breve dell'area cambiata. Vale anche per il passaggio unico e per i provider. Non risolve
   i casi misurati, che condividono davvero cartelle molto usate; togliere lo scope dal passaggio finale ha peggiorato
   tutti i messaggi.
9. **Qualità.** Sui 5 commit misurati il passaggio unico non ha mai dato un corpo corretto; la lettura a parti ne dà 2
   buoni su 5 e copre sempre più della modifica. Il passaggio finale resta il limite del modello da 1.7B.

Prove: test unitari di riconoscimento delle traduzioni (Qt contro TypeScript, gettext, XLIFF, Android, Apple, JSON e
YAML con e senza lingua, `.properties`, `.resx`), conteggio delle voci, parti (ogni estratto una volta, file collegati
insieme, limiti), grammatiche, lettura dei riassunti, prompt finale, generatore con un runner finto (ordine delle
richieste, cache, annullamento) e scelta dello scope.

### Stato di 7.9

Richiesta dopo le misure del task 7.8: sul processore un commit grande richiede minuti e il modello da 1.7B resta il
limite della qualità. Misure: [Motore locale su GPU](performance/phase7-gpu.md).

1. **Backend.** Vulkan su Linux e Windows: un solo eseguibile per NVIDIA, AMD e Intel, che usa i driver già
   installati. Metal sul Mac. CUDA no: le sue librerie peserebbero centinaia di MB per le sole schede NVIDIA.
   Opzione di build `GF_LLM_GPU`, spenta per difetto.
2. **Pacchetto.** Con `GF_LLM_CPU_VARIANTS` il backend Vulkan è il modulo `libggml-vulkan` accanto alle varianti del
   processore, caricato dalla cartella del worker come loro. Senza driver o senza loader Vulkan il modulo non si
   carica e resta il processore.
3. **Protocollo.** Campo facoltativo `gpu` della richiesta: `auto` (predefinito, anche quando manca), `off`, `on`. Il
   protocollo resta 1: un worker v1 ignora il campo. Gli eventi `loaded` e `done` dicono `device`: il nome della GPU o
   `cpu`.
4. **Scelta nel worker.** Una GPU dedicata (le integrate restano fuori), quella con più memoria libera, se la memoria
   basta per il file del modello, il contesto massimo della richiesta e un margine. Il modello va tutto sulla GPU.
   Se la GPU rifiuta il modello o il contesto, con `auto` il worker riprova sul processore nello stesso processo; con
   `on` restituisce l'errore `gpu`. Con `off` nessun tensore e nessuna operazione passa dalla GPU.
5. **Ripiego in GitFlux.** Se il worker cade o risponde male con `auto`, `LocalCommitGenerator` ripete la richiesta
   una volta con `off`. Da lì la sessione resta sul processore, finché l'utente non cambia l'impostazione o riavvia
   GitFlux. Timeout, annullamento, modello mancante e richieste rifiutate non vengono ripetuti.
6. **Impostazioni > AI.** «Accelerazione»: Automatica (predefinita), Solo processore, Sempre la GPU (chiave
   `ai.local.gpu`, assente per Automatica). Sotto, il dispositivo dell'ultima esecuzione e un eventuale errore della
   GPU nella sessione.
7. **Dialogo.** Dopo un ripiego, sopra la risposta: «La GPU non ha funzionato: questa risposta viene dal processore».
   Con la GPU la nota della lettura a parti non parla più di minuti.
8. **Risultati.** Su una RTX 4070 Laptop l'1.7B legge un commit grande in 11–15 secondi, contro 2,5–3 minuti sul
   processore. Il 4B ci mette 22–33 secondi, contro 5,5–8,5 minuti. Memoria video: 2,5 GB e 5 GB. La qualità non
   cambia con il dispositivo. Il 4B scrive corpi migliori, ma va corretto prima di entrare nel catalogo: scope
   letterale, corpi troppo lunghi, tipo `chore`.

9. **Prompt.** Correzioni misurate sulla GPU: lo scope è una parola e mai la parola «scope», e un segnaposto viene
   tolto dal titolo. Il tipo si sceglie da cosa fa la modifica. Il messaggio letto a parti ha al massimo 6 righe di
   corpo. Le righe tagliate dalla grammatica vengono riunite e riportate a capo a 72 caratteri. Il worker chiude la
   risposta quando il modello vuole una riga in più che la grammatica non ammette. Il 4B passa da 2 a 4 messaggi
   buoni su 6.
10. **Modello 4B.** Qwen3 4B Q8_0 nel catalogo (4,28 GB, revisione e SHA-256 fissati), scelto in Impostazioni > AI
    accanto all'1.7B, che resta il predefinito. Il 4B viene consigliato con una GPU: circa 5 GB di memoria video,
    mentre sul processore richiede minuti. Non è misurato per la revisione della bozza né per la divisione, che
    restano con il loro avviso.

11. **Worker v2.** Il workflow `llm-worker.yml` passa a `WORKER_VERSION` 2 e compila con `GF_LLM_GPU=ON`:
    - Linux con `libvulkan-dev` e `glslc`;
    - Windows con il Vulkan SDK di LunarG 1.4.313.2;
    - macOS con Metal.

    Il pacchetto deve contenere il modulo Vulkan, e i casi `no_gpu_*` provano che senza GPU risponde il processore.
    Il controllo del tag accetta che il catalogo dichiari ancora la versione precedente: i pacchetti vi si fissano
    dopo la release.
12. **Aggiornamento dal v1.** Quando il catalogo passa alla versione 2, chi ha installato la v1 vede «Motore: è
    disponibile un aggiornamento» con il pulsante **Aggiorna motore**. Fino ad allora la v1 resta in uso, sul
    processore: ha lo stesso protocollo e ignora il campo `gpu`. L'installazione della v2 rimuove la v1 dopo lo
    scambio.

13. **Release `llm-worker-v2`.** Uscita dal commit `5a11319`. Prima del tag, il pacchetto Linux della CI è stato
    provato a mano sulla RTX 4070: `device` riporta la GPU con `auto` e `cpu` con `off`. Il catalogo è passato alla
    versione 2, con URL, byte e SHA-256 dei tre pacchetti: linux-x64 21,4 MB, windows-x64 24,7 MB, macos-arm64
    1,6 MB. Il modulo Vulkan triplica la dimensione dei pacchetti Linux e Windows.

14. **Contesto in base alla memoria.** Prima di costruire il pacchetto, l'anteprima chiede al worker una «probe»
    (`llm-worker-v3`, circa 0,2 s): quale GPU userebbe e quanta memoria ha libera. `LocalContextPlanner` ne
    ricava il contesto con la regola che il worker applica prima di caricare il modello
    (`LocalEngineProtocol::gpuBytesNeeded`):
    - si pianifica il 90% della memoria libera, a blocchi di 512 token, fino ai 32.768 token nativi di Qwen3;
    - 2.048 token restano liberi per la revisione della bozza, la spiegazione, la divisione e il messaggio finale
      della lettura a parti;
    - sul processore il pacchetto resta di 3.072 token: lì il limite è il tempo.

    Sulla RTX 4070 Laptop (8,2 GB liberi) il 4B passa da 4.608 a 13.824 token di contesto, con 10.240 di
    evidenze; l'1.7B arriva a 28.672. Con un contesto più grande del processore il worker riceve `gpu: on`, così
    non ripiega in silenzio sul processore con un prompt da minuti. Se la memoria viene occupata tra la «probe» e
    l'avvio, l'anteprima ricostruisce il pacchetto per il processore e lo mostra prima di un nuovo invio. Un
    worker v1 o v2 non conosce la «probe» e risponde `bad_request`: resta il pacchetto da 3.072 token. Il
    pacchetto più grande vale anche per i provider esterni, perché è quello mostrato e approvato nell'anteprima.

15. **Qwen3 8B e modello consigliato.** L'8B entra nel catalogo in Q8_0 (per GPU da 12 GB in su) e in Q4_K_M
    (per GPU da 8 GB), con le misure in [phase7-gpu.md](performance/phase7-gpu.md#qwen3-8b). L'anteprima scrive
    quale modello risponde, su quale dispositivo e con quanto contesto. Impostazioni > AI evidenzia in verde il
    modello consigliato per il computer: il più grande che entra nella GPU secondo la «probe», l'1.7B senza GPU.
    Il consiglio non cambia mai la scelta dell'utente.
16. **Release `llm-worker-v3`.** Uscita dal commit `6df36f4`, con la «probe» e la regola delle righe tra le parole.
    Il pacchetto Linux della release risponde alla «probe» con la RTX 4070 Laptop. Il catalogo è passato alla
    versione 3: linux-x64 21,4 MB, windows-x64 24,7 MB, macos-arm64 1,6 MB, con URL, byte e SHA-256 verificati.

Prove: test unitari del protocollo (campo `gpu` letto e scritto, valori rifiutati, default senza campo, `device`
negli eventi e nomi non validi rifiutati) e del ripiego del generatore (una ripetizione sul processore, sessione che
resta sul processore, `on` mai ripetuto, timeout non ripetuto, senza stato condiviso ogni volta la GPU). Impostazione
salvata e riletta, valore sconosciuto letto come Automatica. Test QML del controllo e della riga del dispositivo.
Test del worker `no_gpu_on` e `no_gpu_auto` senza driver Vulkan, anche sul pacchetto.

### Criterio di verifica del task 7.2a

Fissare prima della prova i [fatti e le righe necessarie](../scripts/benchmarks/ai/commit-facts.json). A 3.072
token per inventario ed estratti, controllare per ogni fatto che tutte le righe richieste siano
disponibili nel file giusto. Il pacchetto è quello prodotto dal motore C++ e i token si contano con
il tokenizer di Qwen3 nell'harness Python, non con la stima dell'app. Riportare anche i commit coperti per intero e quelli privi di riscontri.
Riportare i risultati separati per [fatti di profondità e di ampiezza](../scripts/benchmarks/ai/commit-fact-kinds.json).

**Base attuale** — La rotazione con percorso unico copre 29 fatti su 36 (25 su 30 di profondità,
4 su 6 di ampiezza) e tutti e due i fatti in 13 commit su 18. Anche scegliendo a posteriori il metodo
migliore per ogni fatto, a 3.072 token non si supera 30/36. Nessuno dei selettori provati raggiunge
tutti i fatti, quindi questo obiettivo non può bloccare la consegna.

Il task 7.2a si chiude con la base attuale. L'indicatore di copertura e l'inclusione manuale di un
blocco si chiudono in 7.2c. La ricerca sul selettore prosegue in parallelo. Un nuovo selettore sostituisce la base solo se,
a parità di token, recupera più fatti senza perderne altri sui 18 casi e poi su nuovi casi riservati.
La prossima prova mantiene l'ordine della rotazione e allarga soltanto l'unità ai rami adiacenti della
stessa decisione. Per i commit oltre il budget, in 7.4a, confrontare anche una sintesi in due passaggi:
prima per file o componente, poi per l'intero commit.

Il watcher serve per lo sviluppo. I 18 casi, ora valutati, diventano una suite di regressione.
Ripetere la verifica finale su casi indipendenti mai usati per correggere le regole e riesaminare
manualmente le prove equivalenti e le eventuali omissioni. Le percentuali lessicali da sole non
possono chiudere il task.

### Come scegliere il modello e verificare il costo

1. **Confronto ripetibile.** Ricostruire diff storici partendo dal genitore, usando solo la cronologia
   precedente per lo stile. Aggiungere casi controllati in italiano e inglese, modifiche indipendenti,
   file sensibili e istruzioni ostili inserite nei diff. Tenere separati i casi usati per affinare
   le regole da quelli usati per la valutazione finale.
2. **Qualità.** Confrontare sintesi deterministica e modelli con le stesse selezioni di estratti,
   a parità di limite. Includere anche una selezione manuale per distinguere un errore del selettore da
   uno del modello. Valutare alla cieca fedeltà dei fatti, intento, scope, lingua, motivazioni inventate
   e quantità di correzioni necessarie. Il testo storico è un termine
   di confronto e può contenere informazioni impossibili da dedurre dal diff.
3. **Risorse.** Confrontare build di riferimento, AI spenta, AI abilitata a riposo e generazione. Registrare
   dimensione pacchetto, avvio, CPU a riposo, RAM di picco e dopo l'uscita del processo, tempo al primo
   testo e alla bozza completa, mediana e p95. Ripetere con 1, 30 e 100 repository secondo la
   [metodologia di Fase 0](phase0-benchmarks.md). Un aumento ripetibile a riposo richiede indagine.
4. **Decisione di rilascio.** Preferire la combinazione più leggera che mantiene la qualità richiesta
   nel confronto umano. Pubblicare risultati e configurazione di prova prima di assegnare un modello
   consigliato. Invii senza consenso, accesso a contenuti fuori ambito, bozze sovrascritte e nuove
   attività AI a opzione spenta bloccano il rilascio indipendentemente dai tempi misurati.
