# Fase 7 — Valuta due commit con Qwen3 1.7B e 4B (task 7b.4)

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · [Script riproducibile](../../scripts/benchmarks/ai/split_benchmark.py) · 16 dicembre 2026

**Nessun modello locale divide in modo affidabile.** Su 14 coppie di commit indipendenti messe insieme
nello staging, il 4B ne divide 6 esattamente nei due commit originali. Su 8 commit reali divide anche 5 commit
che andavano lasciati interi. L'1.7B divide giusta 1 coppia su 14.

Il 4B tende a dividere per strato e non per scopo: interfaccia contro backend, codice contro test. In 2 dei 5
allarmi ha messo i test in un gruppo e il codice che verificano nell'altro.

**Decisione.**
- L'azione resta disponibile con ogni provider, perché è solo una proposta: GitFlux non tocca mai l'indice.
- In locale il dialogo avvisa che il modello installato trova raramente i gruppi giusti
  (`LocalModel::assessesSplits` è falso).
- GitFlux segnala da sé un gruppo fatto di soli test. Non cambia il giudizio del modello.
- La qualità con i provider esterni non è misurata: va ripetuta con lo stesso script prima di presentare
  l'azione come affidabile.

## Impianto

- **Coppie.** 14 coppie di commit consecutivi di GitFlux, con scopi diversi e senza file in comune (`PAIRS` nello
  script). Le modifiche vanno dal genitore del primo al secondo, come se fossero in staging insieme
  (`gf_ai_evidence --split-for <secondo> --split-base <genitore del primo>`). La risposta giusta divide i file
  dei due commit.
- **Commit singoli.** I primi 8 commit con almeno due file dei [fatti annotati](../../scripts/benchmarks/ai/commit-facts.json).
  La risposta attesa è "together". Una divisione è un *allarme*: alcuni commit reali si potrebbero dividere,
  quindi le risposte vanno lette.
- **Richieste.** Prompt, grammatica e lettura della risposta sono quelli dell'app (`CommitSplitter`):
  - pacchetto a 3.072 token e file numerati F1, F2…;
  - `gf_llm_worker` con 8 thread, temperatura 0 e seme 1;
  - contesto di 4.608 token più l'elenco dei file e la risposta più lunga (`CommitSplitter::extraContextTokens`).
- **Esiti per una coppia:**
  - *esatta*: i due gruppi sono i file dei due commit;
  - *pura*: ogni gruppo prende file di un solo commit, ma qualche file resta fuori;
  - *insieme*: il modello non divide;
  - *mista* o *non chiara*: un gruppo mescola i due commit, oppure la divisione non regge alla verifica.
- **Modelli.** Qwen3 1.7B e 4B Q8_0, senza ragionamento, gli stessi file di 7.4a.
- **Macchina.** i9-13900HX su Linux. Durante i primi casi del 4B una compilazione occupava 3 core.

```sh
python3 scripts/benchmarks/ai/split_benchmark.py . --worker build/llm-worker/gf_llm_worker \
    --models ~/models/qwen3/Qwen3-4B-Q8_0.gguf ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf --out out/split
# dopo una modifica ai controlli, senza rieseguire i modelli:
python3 scripts/benchmarks/ai/split_benchmark.py . --rescore out/split/results.json --out out/rescore
```

## Risultati

| Modello | Coppie esatte | Pure | Insieme | Miste o non chiare | Singoli interi | Allarmi | di cui solo test | Non chiari | Scarti | Tempo per caso |
|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| 4B | **6/14** | 0 | 1 | 7 | 2/8 | **5** | 2 | 1 | 8 | ~71 s |
| 1.7B | 1/14 | 4 | 5 | 4 | 4/8 | 1 | 0 | 3 | 32 | ~29 s |

Gli *scarti* sono etichette che lo staging non ha, file messi in due gruppi o gruppi oltre il secondo.
L'1.7B ne produce molti e spesso lascia fuori file. Le sue 4 coppie "pure" hanno un gruppo di un solo file e
il resto non assegnato.

| Caso | Commit | 4B | 1.7B |
|:--|:--|:--|:--|
| 742e156 + 5259c52 | reset da un ramo / documento di Fase 7 | mista | pura |
| 90838e2 + ac12ef3 | ricerca dei workspace / avanzamento del clone | mista | insieme |
| 83abac3 + c016b97 | URL di Forgejo e Gitea / selettore dei repository | mista | pura |
| 7fe0659 + 040483c | host SSH non Git / barra laterale dei provider | esatta | pura |
| bba7707 + bf4580e | dialogo di clone / documento sul vault | mista | pura |
| f1c8c6c + d692a2e | voci desktop doppie / layout del dialogo di clone | esatta | insieme |
| 1dc91d5 + 42f3004 | scorciatoie da tastiera / checklist della V1 | esatta | esatta |
| 6298ab3 + 1dc91d5 | ricerca nei commit / scorciatoie da tastiera | insieme | mista |
| c4b4f6e + 391e38a | `.nojekyll` / installer Inno Setup | mista | non chiara |
| b3419b2 + 04a9cf8 | `std::function` / pubblicazione WinGet | esatta | non chiara |
| ecbc478 + 57a37df | `gmtime_s` su MSVC / runner macOS | esatta | insieme |
| 466e2f0 + 1ac0e02 | raggi degli angoli in QML / installazione di Qt su Windows | esatta | insieme |
| 794418f + 33c2827 | nome dell'app / hit-testing dei rami | mista | mista |
| 1ee3ac1 + b7a4583 | file non tracciati / pacchetti Qt di Ubuntu | mista | insieme |
| 00096d7 | barra superiore della home | insieme | allarme |
| 02f5691 | blocchi del Markdown | allarme (test a parte) | insieme |
| 030c2b4 | servizi dell'applicazione | insieme | insieme |
| 031b2d0 | colore delle schede del terminale | allarme (test a parte) | non chiaro |
| 032c5ad | escaping HTML condiviso | non chiaro | non chiaro |
| 040483c | barra laterale dei provider | allarme | non chiaro |
| 04e595c | selettore dei repository del clone | allarme | insieme |
| 0728880 | `lupdate` e traduzioni | allarme | insieme |

Il 4B divide bene quando i due commit toccano aree lontane: un file di CI e un file di codice, la documentazione
e l'interfaccia. Quando entrambi i commit toccano l'interfaccia o i servizi, raggruppa per tipo di file.

## Altri formati provati

Sulle prime coppie sono stati provati due formati con una riga obbligatoria per ogni file, sul modello della
lezione di 7b.1:
- `F1: <cosa cambia> => A|B`, poi lo scopo di A e di B. L'1.7B ha messo tutti i file in A in 4 coppie su 4.
- Prima lo scopo di A e di B, poi `F1: A|B` per ogni file. L'1.7B ha messo tutti i file in A in 6 coppie su 6,
  il 4B in 3 su 3. Il 4B ha descritto i due scopi nella stessa frase di A.

Con una riga per file nessun modello divide più. Il formato dell'app chiede prima il giudizio, "together"
oppure "split", e poi i gruppi. È l'unico con cui il 4B ha diviso giusto.

## Collegamenti frase per frase

Questa misura non valuta i collegamenti sperimentali da una frase del messaggio alla sua prova. I gruppi di
7b.4 citano file interi, non righe. Quei collegamenti richiedono una valutazione umana a parte e restano
sperimentali.

## Limiti

- 14 coppie e 8 commit di un solo repository, in inglese. Le coppie sono state scelte a mano tra i commit
  consecutivi senza file in comune, prima di eseguire qualsiasi modello.
- Una coppia vera nello staging ha spesso anche file in comune. GitFlux divide solo per file interi: quel caso
  richiede uno staging parziale, che resta all'utente.
- Il prompt non è stato ottimizzato su questi casi: è la prima versione, con due formati alternativi peggiori.
