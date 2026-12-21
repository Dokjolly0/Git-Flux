# Fase 7 — Modifiche grandi con il motore locale (task 7.8)

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · [Script riproducibile](../../scripts/benchmarks/ai/digest_benchmark.py) · 18 dicembre 2026

**Per i commit grandi la lettura a parti dà messaggi che coprono la modifica, il passaggio unico no.** Su 5 commit
reali da 10.000 a 17.000 token di righe cambiate, con Qwen3 1.7B:
- il passaggio unico sul pacchetto da 3.072 token ha ricopiato il diff in 3 casi su 5 e in 2 ha descritto solo la
  documentazione (`feat(docs): …`);
- la lettura a parti ha descritto ogni volta lo scopo principale e le parti secondarie: impostazioni, interfaccia,
  test, traduzioni.

Il costo è l'attesa: da 3 a 7,5 minuti contro circa un minuto, sul processore e con la macchina non scarica. Il
passaggio finale resta il punto debole del modello piccolo: sugli stessi riassunti, nella versione rilasciata, 2
messaggi su 5 sono buoni, 1 ricopia un'istruzione al posto del corpo, 2 hanno un corpo di una riga. Lo scope è
sbagliato in 4 su 5.

**Decisione.**
- Lettura a parti solo in locale, solo per il messaggio di commit e solo quando il pacchetto lascia fuori almeno un
  sesto del budget, da 2 a 16 parti. Il dialogo dice prima quante parti e mostra il tempo rimasto.
- Parti una dopo l'altra, senza worker in parallelo: sul processore ibrido della misura il parallelo è più lento.
- Traduzioni contate da GitFlux, senza modello.
- Nel passaggio finale lo scope del profilo resta; grammatica in caratteri latini e righe del corpo fino a 120 caratteri.

## Impianto

- **Macchina.** Intel i9-13900HX, 8 core P e 16 core E, 32 thread, 30 GB di RAM. Worker della release
  `llm-worker-v1` installato dall'app, Qwen3 1.7B Q8_0, 8 thread (il valore predefinito min(8, metà dei thread)).
- **Richieste.** Prompt, grammatiche e lettura dei riassunti sono quelli dell'app (`CommitDigest`, tramite
  `gf_ai_evidence --request-for <commit> --digest plan|<risposte>`). Parti a temperatura 0, messaggio a 0,2 come il
  passaggio unico.
- **Commit.** Il commit di 7.7 (`e682c3d`, la modifica su cui è nata la richiesta) e 4 commit di `main` fra il 75° e
  il 95° percentile di dimensione degli ultimi 200: `f6c5853`, `2097750`, `a15b496`, `44500d5`.

## Dimensioni

Il diff completo dello staging di 7.7 vale 18.413 token col tokenizer reale (13.850 senza righe di contesto). Sugli
ultimi 200 commit di `main`, convertendo i byte con lo stesso rapporto: mediana circa 3.900 token, 75° percentile circa
11.000, 90° circa 22.000, 95° circa 31.000. Il pacchetto da 3.072 copre per intero meno della metà dei commit.

## Parallelo

Prima versione delle parti (11 parti, tagliate su file e blocchi, traduzioni incluse; 21.614 token in tutto),
macchina scarica (carico 0,6):

| Worker × thread | Tempo delle 11 parti | Lettura del prompt per worker |
|:--|--:|--:|
| **1 × 8** | **163 s** | 140–190 token/s |
| 2 × 8 | 241 s | ~50 token/s |
| 3 × 8 | 195 s | ~40 token/s |
| 4 × 6 | 200 s | ~30 token/s |

- Con due worker ognuno rallenta di più di tre volte: i thread di llama.cpp si sincronizzano a ogni passo e i core E
  dettano il ritmo; c'è anche la contesa sulla memoria. Su processori con core tutti uguali potrebbe andare
  diversamente; non è misurato.
- Con 8 thread i testi sono identici con 1, 2 o 3 worker; con 6 thread 6 riassunti su 11 cambiano. Il risultato
  dipende dal numero di thread, non dal parallelismo.
- In quella versione 3 riassunti su 11 contenevano parole cinesi e 2 parti erano solo traduzioni. Da qui la grammatica
  in caratteri latini e le traduzioni contate da GitFlux.

## Lettura a parti contro passaggio unico

Versione dell'app, 5 commit. La macchina non era scarica (altri programmi, carico medio fra 8 e 13): la lettura del
prompt è scesa da circa 165 a 46–83 token/s, quindi i tempi sono pessimistici.

| Commit | Parti | Token delle parti | Lettura a parti | Passaggio unico |
|:--|--:|--:|--:|--:|
| `e682c3d` invio senza conferma | 5 | 10.862 | 179 s | 56 s |
| `f6c5853` menu contestuali | 5 | 10.480 | 190 s | 88 s |
| `2097750` layout salvati | 5 | 11.747 | 303 s | 66 s |
| `a15b496` azioni contestuali | 7 | 16.994 | 445 s | 45 s |
| `44500d5` statistiche del codice | 5 | 11.954 | 244 s | 67 s |

Il passaggio finale legge da 800 a 1.150 token: inventario, riassunti e righe delle traduzioni.

**Passaggio unico.** In 3 casi su 5 il corpo ricopia righe del diff (`+ Q_INVOKABLE …`, righe della documentazione); in
2 il titolo descrive solo la documentazione (`feat(docs): update documentation for workspace layout customization`)
perché il pacchetto ne era pieno. Nessun corpo descrive la modifica.

**Lettura a parti.** Ogni messaggio nomina lo scopo principale e copre le parti secondarie. Per `44500d5`:

```
add code stats features and translations

Add code statistics features with exclusions, embedded code counting, and export options.
Enhance CodeStatsModal.qml with exclusions panel and improved UI.
Improve Tokei's ability to run on `.` inside repositories.
Update exclusion panel with pattern editor and preset management.
Add "Ignore files" section with checkboxes for .gitignore, .ignore, .tokeignore.
Add "Embedded code" checkbox to count code in other files.
Enhance test coverage for code stats modal functionality.
```

Difetti rimasti, propri del modello:
- corpi più lunghi dei 6 punti chiesti, con nomi di funzioni e a volte di file;
- qualche riga che riformula due volte la stessa cosa.

Difetti trovati in questa misura:
- **scope** `history-rewrite` in tutti e 5. Il profilo di stile suggerisce lo scope dei commit recenti, che
  condividevano con la modifica cartelle molto usate come `src/desktop/ui/qml/views/`; senza codice da leggere il
  modello lo prende sempre. Ora il prompt nomina uno scope solo se è stato usato sugli stessi file o cartelle, non solo
  sulla stessa cartella di primo livello (`scopeMatchesPaths`). Qui non basta: le cartelle sono condivise davvero;
- **parole tagliate** nel corpo: la grammatica chiudeva le righe a 90 caratteri;
- **una parola cinese** nel titolo di `2097750` («Dock布局»).

## Varianti del passaggio finale

Rieseguito solo il passaggio finale sui riassunti salvati della misura precedente (circa 20 s per commit).

| Variante | Esito sui 5 commit |
|:--|:--|
| Nessuno scope suggerito, righe del corpo fino a 200 caratteri | Peggio: `feat(docs)` in 5 su 5, il titolo ripetuto in ogni riga del corpo, 2 messaggi che descrivono il formato dei dati («add inventory and summary of changes») |
| Istruzioni riscritte senza la parola «inventory», scope neutro | Peggio: `feat(docs)` e righe del corpo nella forma `feat(...)` |
| **Istruzioni della misura, righe fino a 120, caratteri latini senza «‣» (rilasciata)** | 2 buoni (`e682c3d`, `44500d5`), 1 ricopia l'istruzione «Add a short body…» (`f6c5853`), 2 con il corpo di una riga |
| Come la rilasciata, temperatura 0 | Simile: un corpo in più completo (`2097750`), uno con rimozioni inventate (`44500d5`) |

- Senza uno scope suggerito il modello si orienta peggio anche nel corpo: lo scope del profilo resta.
- La prima grammatica latina ammetteva l'intervallo U+2010–U+2027: il modello ha riempito una riga di «‣». Ora sono
  ammessi solo trattini, virgolette tipografiche e puntini.
- La temperatura del messaggio resta 0,2, come nel passaggio unico.

**Cosa resta da fare.** Il passaggio finale richiede un modello più capace del 1.7B per essere affidabile: con un 4B
o con una GPU il costo scende. La lettura a parti resta utile già ora perché il passaggio unico, su queste modifiche,
non produce mai un corpo corretto.
