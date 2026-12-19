# Fase 7 — Motore locale su GPU con Vulkan (task 7.9)

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · [Script riproducibile](../../scripts/benchmarks/ai/digest_benchmark.py) · 18 dicembre 2026

**Sulla GPU il motore locale è circa 15 volte più veloce del processore.** Il processore usato è un i9-13900HX con 8 thread, la GPU una RTX 4070 Laptop.
- Il prompt viene letto circa 80 volte più in fretta.
- La risposta viene generata circa 6 volte più in fretta.

Tempi per un messaggio:

| Messaggio | 1.7B su GPU | 1.7B sul processore |
|:--|--:|--:|
| Commit grande, letto a parti | 11–15 s | 2,5–3 min |
| Commit piccolo | 1,5–5 s | 20–50 s |

Il 4B su GPU legge un commit grande in 22–33 secondi; sul processore ci mette 5,5–8,5 minuti.

**La GPU cambia la velocità, non la qualità.**
- Con l'1.7B restano i difetti del [task 7.8](phase7-digest.md): il titolo ripetuto in ogni riga del corpo, file elencati invece del comportamento.
- Il 4B scrive corpi molto migliori: 2 messaggi buoni su 6, che diventano 4 su 6 dopo le [correzioni del prompt](#correzioni-del-prompt). Prima delle correzioni:
  - scriveva `docs(scope):` alla lettera;
  - un corpo arrivava al limite di 384 token;
  - sceglieva il tipo `chore` dove non serviva.

**Decisione.**
- **Backend.** Vulkan su Linux e Windows, Metal sul Mac, CUDA mai.
- **Modulo.** Il backend Vulkan è un modulo del pacchetto accanto alle varianti del processore. Senza driver Vulkan il modulo non si carica e resta il processore.
- **Scelta della GPU.** Automatica: una GPU dedicata se ha la memoria per il modello, altrimenti il processore.
- **Ripiego.** Se un'esecuzione sulla GPU fallisce, GitFlux la ripete una volta sul processore e la sessione resta sul processore.
- **Il 4B nel catalogo,** dopo le correzioni del prompt.

## Impianto

- **Macchina.**
  - Processore Intel i9-13900HX, 30 GB di RAM.
  - GPU dedicata NVIDIA GeForce RTX 4070 Laptop, 8 GB, driver 620.73.04, Vulkan 1.4; grafica integrata Intel UHD.
  - Carico medio della macchina tra 6 e 10 durante tutte le misure.
- **Worker.**
  - `gf_llm_worker` costruito con `-DGF_LLM_CPU_VARIANTS=ON -DGF_LLM_GPU=ON`, llama.cpp b8681.
  - Thread predefiniti, min(8, metà dei thread).
  - `gpu` impostato su `on` per le misure su GPU e su `off` per quelle sul processore. Sono lo stesso eseguibile e la stessa build.
- **Modelli.** Qwen3 1.7B Q8_0 (quello del catalogo) e Qwen3 4B Q8_0 (4,28 GB, non nel catalogo).
- **Richieste.** Prompt e grammatiche sono quelli dell'app, come nel task 7.8:
  - parti a temperatura 0;
  - messaggio a 0,2;
  - contesto 4.608 token, 5.632 per il messaggio dai riassunti.
- **Commit.** I 5 commit grandi del task 7.8 (`e682c3d`, `f6c5853`, `2097750`, `a15b496`, `44500d5`) più `e3f8df6`, piccolo, che si legge in un passaggio unico.
- **Memoria video.** Il picco di `memory.used` di `nvidia-smi`, campionato ogni 100 ms. Comprende circa 20–70 MiB usati dal desktop.

## Tempi

Secondi dal primo avvio del worker all'ultima risposta. Per i commit grandi, «parti» è la lettura a parti dell'app e «unico» il passaggio unico sul pacchetto.

| Commit | Parti | 1.7B GPU parti | 1.7B GPU unico | 4B GPU parti | 4B GPU unico | 1.7B proc. parti | 1.7B proc. unico | 4B proc. parti | 4B proc. unico |
|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `e3f8df6` | 1 | — | 4,7* | — | 12,7* | — | 21,5 | — | 59,1 |
| `e682c3d` | 5 | 12,3 | 2,6 | 22,7 | 4,8 | 166,3 | 50,3 | 375,7 | 95,4 |
| `f6c5853` | 5 | 10,6 | 3,6 | 23,5 | 4,5 | 146,9 | 43,0 | 333,1 | 108,3 |
| `2097750` | 5 | 12,4 | 1,4 | 22,4 | 4,5 | 143,6 | 33,2 | 357,7 | 102,3 |
| `a15b496` | 7 | 14,5 | 1,5 | 32,7 | 4,3 | 194,1 | 33,0 | 516,7 | 101,7 |
| `44500d5` | 5 | 12,9 | 1,5 | 25,6 | 4,8 | 139,9 | 34,7 | 373,6 | 94,1 |

\* Prima richiesta della misura: comprende circa 2 secondi di preparazione delle pipeline Vulkan, che il driver poi tiene in cache. Le richieste successive dello stesso tipo partono senza.

Velocità, in token al secondo:

| | 1.7B GPU | 4B GPU | 1.7B processore | 4B processore |
|:--|--:|--:|--:|--:|
| Lettura del prompt (parti) | 7.700–8.200 | 2.900–3.000 | 90–114 | 37–41 |
| Generazione | 78–100 | 43–45 | 15–19 | 7–10 |

Memoria video al picco: 2,4–2,5 GB con l'1.7B, 4,8–5,0 GB con il 4B. Il controllo della memoria del worker chiede il file del modello più 160 KiB per token di contesto più 768 MiB di margine:
- 1.7B: 1,8 + 0,9 + 0,75 ≈ 3,5 GB;
- 4B: 4,3 + 0,9 + 0,75 ≈ 6 GB.

In entrambi i casi la stima è più alta della memoria misurata, quindi il worker non prova mai a caricare un modello che non ci sta.

## Processore e GPU a temperatura 0

Il testo non è identico: con l'1.7B 9 riassunti di parte su 27 sono uguali, con il 4B 6 su 27. I calcoli in virgola mobile seguono un ordine diverso, e a parità di logit quasi uguali basta questo per scegliere un altro token. Le differenze sono di dettaglio: la prima riga di una parte è quasi sempre la stessa, mentre le altre a volte descrivono un altro aspetto della stessa parte. Per esempio, su `e682c3d` la seconda riga parla delle preferenze dell'utente nella versione della GPU, e del cambio di provider dopo l'approvazione in quella del processore. Nessuna delle due versioni è sistematicamente migliore. Quindi:
- un test che confronta il testo esatto vale per un solo dispositivo;
- la cache dei riassunti del task 7.8 resta valida, perché la chiave non comprende il dispositivo e un riassunto del processore resta un buon riassunto.

## Qualità dei messaggi

Letture a parti per i commit grandi e passaggio unico per `e3f8df6`, con lo stesso giudizio del task 7.8.

| Commit | 1.7B GPU | 4B GPU |
|:--|:--|:--|
| `e3f8df6` | Titolo «add provider message and visibility logic», senza corpo, seguito dall'elenco dei file | **Buono**: dice che le parti del provider compaiono solo con un provider pronto; tipo `feat` invece di `fix` |
| `e682c3d` | Una riga per funzione o file, con i nomi del codice | **Buono**: modalità, approvazione, dialogo, test |
| `f6c5853` | `feat(history-rewrite):` ripetuto in ogni riga | Descrittivo ma lungo (13 righe), tipo `chore` |
| `2097750` | `feat(history-rewrite):` ripetuto in ogni riga | Buon corpo, titolo `docs(scope):` con «scope» alla lettera |
| `a15b496` | Corpo di una riga | Corpo lungo e troncato al limite di 384 token; `docs(scope):` |
| `44500d5` | Elenco di dettagli dell'interfaccia | Descrittivo ma lungo, tipo `chore` |

I difetti del 4B dipendono dal prompt e dalla grammatica, non dal dispositivo. Da correggere prima di metterlo nel catalogo:
- **Scope letterale.** «A scope is expected: a short name of the area…» viene letto come la parola `scope`.
- **Corpo troppo lungo.** Serve un limite di righe più stretto nel passaggio finale, in modo che la risposta stia nei 384 token.
- **Tipo `chore`.** Va proposto solo quando la storia del repository lo usa per modifiche simili.

## Correzioni del prompt

Misurate solo su GPU: la qualità non dipende dal dispositivo, e sulla GPU ogni commit richiede pochi secondi. Per ogni difetto, la correzione:
- **Scope letterale.** L'istruzione ora chiede «one short word for the area the changed paths belong to, such as the folder they share. Write that word, never the word "scope"». Come rete di sicurezza, GitFlux toglie dal titolo uno scope segnaposto (`scope`, `area`, `module`, `component`): `docs(scope): x` diventa `docs: x`.
- **Tipo.** Il prompt spiega come scegliere: `feat` per un comportamento nuovo, `fix` per un comportamento esistente sbagliato (anche una schermata che mostrava la cosa sbagliata), e gli altri tipi solo quando la modifica non è altro. Il titolo dice cosa cambia per chi usa il codice o l'app, mai quale file è cambiato.
- **Corpo troppo lungo.** La grammatica del messaggio letto a parti ammette 6 righe di corpo, come già chiedeva il prompt, e non più 13. Il prompt chiede una frase sotto i 100 caratteri per riga.
- **Riempimento.** Al limite delle righe l'1.7B, che voleva andare a capo, riempiva la riga di `”””`. Ora il worker chiude la risposta quando il modello vuole una riga in più che la grammatica non ammette, e la risposta è già completa.
- **Parole spezzate.** Il 4B scrive paragrafi, e al limite di 120 caratteri la grammatica spezzava le parole (`Im` / `plements`). GitFlux ora riunisce le righe tagliate esattamente al limite e va a capo a 72 caratteri tra una parola e l'altra.
- **Parole incollate.** Nel passaggio unico il limite era di 90 caratteri. Al limite la grammatica accettava la parola senza lo spazio davanti, e il messaggio diventava «The catalognow». Con 200 caratteri succedeva lo stesso: «numberin», «alsobeen». Il 4B scrive un paragrafo per riga: su 9 commit le righe arrivano a 467 caratteri, con al massimo 106 token. Il limite di riga ora è 600 caratteri per entrambi i percorsi. GitFlux va a capo a 72 anche nel passaggio unico.

Risultato sugli stessi 6 commit:

| | Prima | Dopo |
|:--|:--|:--|
| 4B | 2 buoni su 6; `docs(scope)` 2 volte, `chore` 2 volte, 1 corpo troncato | **4 buoni su 6**, senza scope letterale, `chore` o corpi troncati. `e3f8df6` ha un corpo di una riga generica («updated to reflect the current state»); `f6c5853` è lungo e nomina metodi del codice |
| 1.7B | Titolo ripetuto nel corpo, file elencati | Uguale, ma senza `”””`. Su `e3f8df6` ricopia il diff; il prompt precedente, provato con 4 seed, elencava i file in tutti e quattro i casi |

Il tipo resta incerto anche con il 4B. Provato con 4 seed nel passaggio unico, prima e dopo la correzione:
- `e682c3d`, una funzione nuova: `feat` 3 volte su 4, contro 1 su 4 prima;
- `e3f8df6`, una correzione dell'interfaccia: sempre `feat`, mentre prima era `fix` 1 volta su 4.

Resta lo scope `history-rewrite` su 4 commit su 6, con entrambi i modelli. Viene dal profilo di stile: quei commit condividono davvero le cartelle dei commit recenti (vedi il task 7.8).

## Qwen3 8B

Misurato su 9 commit con il prompt corretto, temperatura 0,2, passaggio unico a 4.608 token:

| | Tempo per messaggio | Memoria |
|:--|:--|:--|
| 8B Q4_K_M, RTX 4070 Laptop | 4–5 s | 5,3 GiB di memoria video |
| 8B Q4_K_M, processore | 82 s | 8,9 GiB di RAM |
| 8B Q8_0, processore | 52–190 s | 9,1 GiB di RAM |

La Q8_0 (8,7 GB) non entra in 8 GB di memoria video: la sua memoria su GPU nel catalogo è una stima, circa 9,8 GB.
Sul processore la Q4_K_M usa quasi la stessa RAM della Q8_0, perché ggml tiene una copia dei pesi Q4_K
riorganizzata per il processore.

Qualità rispetto al 4B sugli stessi commit:
- i titoli sono i più precisi, per esempio «implement workspace layout persistence and presets»;
- nessun `chore` per una funzione e nessuno scope letterale;
- sul commit del catalogo v2 sceglie `feat`, dove il 4B scrive `fix` 3 volte su 3;
- però sceglie `feat` anche per le correzioni;
- Q4_K_M e Q8_0 usano quasi le stesse parole: sull'8B la quantizzazione a 4 bit costa poco.

Nel catalogo entrano entrambe: la Q8_0 per una GPU con 12 GB o più (una RTX 4090), la Q4_K_M per una da 8 GB.

## Documentazione dopo il codice

Su `3b5af01`, che fissa nel catalogo i pacchetti `llm-worker-v3`, l'8B Q4 scriveva «add Qwen3 8B model support
and GPU probe». L'8B era entrato due commit prima: lo diceva il testo aggiunto alla documentazione, che il
pacchetto mostrava per primo, in ordine alfabetico. Una regola nel prompt («la documentazione può descrivere
lavoro precedente») non cambiava il messaggio. Ora gli estratti dei file in prosa (`.md`, `.rst`, `.adoc`,
`.txt`) vengono dopo quelli del codice, se il commit cambia anche del codice; l'inventario resta uguale. Se il
pacchetto va accorciato, perde prima la prosa. Con l'8B Q4 il messaggio diventa «update llm-worker to v3», con
URL, dimensioni e SHA-256.

Prova sugli ultimi 12 commit (da `1f482bb` a `3b5af01`), sulla RTX 4070 Laptop, con il contesto che GitFlux
pianifica dalla «probe»: 26.624 token per l'1.7B, 11.776 per il 4B, 7.168 per l'8B Q4. L'8B Q8_0 non entra in
8 GB e non è stato provato.

| | Contenuto corretto | Tipo corretto | Tempo per messaggio |
|:--|:--|:--|:--|
| 1.7B | 3 su 12 | 8 su 12 | 1–4 s |
| 4B | 12 su 12 | 7 su 12 | 2–15 s |
| 8B Q4 | 11 su 12 | 9 su 12 | 2–8 s |

Difetti trovati:
- **1.7B:** ricopia righe del diff o l'elenco dei file nel corpo, ripete il titolo in più varianti, e su
  `63f197b` passa al cinese. Con il pacchetto da 3.072 token i messaggi sono gli stessi: quei commit ci
  entravano già, quindi non dipende dal contesto più grande.
- **Tipo:** nessun modello sceglie `ci` per i due commit che toccano solo `.github/workflows`. Il 4B scrive
  `fix` anche per funzioni nuove (`8eca344`, `76fc35e`); l'8B scrive `feat` per la correzione `4f1ae13`.
- **Titolo che continua nel corpo.** Su `63f197b` l'8B arriva al limite del titolo e prosegue la frase nella
  prima riga del corpo («…to UI and» / «logic. The local…»); l'1.7B fa lo stesso su `3b5af01` e `8eca344`.
- **Righe spezzate.** L'8B va a capo da solo verso 80 colonne; GitFlux riavvolgeva ogni riga a 72 da sola e
  lasciava una o due parole su una riga («This includes»).

## Correzioni dopo la prova sui 12 commit

- **Tipo dai percorsi.** Se ogni file cambiato è configurazione della CI (`.github/workflows`, `.gitlab-ci.yml`,
  `Jenkinsfile`…), documentazione, test o script di build, il tipo è `ci`, `docs`, `test` o `build`, purché la
  storia del repository lo usi. Il prompt lo dice, e la grammatica locale ammette solo quel tipo.
- **Grammatica del corpo.** Solo alfabeto latino, e una riga non può iniziare come una riga di diff, un percorso,
  un tag o un titolo (`+`, `-` senza spazio, `/`, `<`, `>`, `@`, `#`, `` ` ``, `|`). `- ` apre ancora un elenco.
- **Riparazione del messaggio** (`LocalMessageRepair`), prima del riavvolgimento:
  - un titolo che finisce con una parola sospesa (*and*, *to*, *with*…) la perde, e il frammento che
    completava la frase esce dal corpo;
  - al limite della grammatica l'ultima parola, forse tagliata («FluxSegmentedCo»), esce dal titolo;
  - un secondo prefisso esce dal titolo («ci: feat: update» diventa «ci: update»);
  - la maiuscola dopo i due punti diventa minuscola, se la parola non è un nome («Add», non «GPU» o «Qwen3»);
  - escono dal corpo i percorsi, i separatori `--`, le intestazioni `type(scope):`, le righe di codice, il
    titolo ripetuto e le righe già scritte.
- **Riavvolgimento.** Le righe di un paragrafo vengono unite prima di andare a capo a 72.

Stessi 12 commit e stessi modelli, dopo le correzioni:

| | Contenuto corretto | Tipo corretto |
|:--|:--|:--|
| 1.7B | 9 su 12 | 10 su 12 |
| 4B | 12 su 12 | 9 su 12 |
| 8B Q4 | 11 su 12 | 11 su 12 |

Restano due difetti:
- **1.7B:** su `2530411` e `29dcf33` il corpo è ancora un elenco di conteggi o di frammenti.
- **`feat` o `fix`:** dipende dal significato del cambiamento. Il 4B sbaglia 3 volte, l'8B una (`4f1ae13`).

La regola sull'ultima parola al limite costa una parola intera in un caso su 36: il 4B su `29dcf33` perde
«details» («…with gpu memory»).

## Ripiego sul processore

Prove con il worker della build GPU:
- `VK_ICD_FILENAMES` impostata su un file inesistente simula un computer senza driver Vulkan;
- con `gpu` su `auto` risponde il processore (`"device":"cpu"`);
- con `gpu` su `on` il worker restituisce l'errore `gpu` prima di caricare il modello;
- i due casi sono nei test del worker (`no_gpu_auto`, `no_gpu_on`), che girano anche sul pacchetto in CI.

Se la GPU rifiuta il modello o il contesto, il worker riprova sul processore nello stesso processo. Se invece il processo cade, per esempio per un errore del driver, GitFlux ripete la richiesta una volta con `gpu` su `off` e lo dice nel dialogo.

## Cosa resta

- La memoria su GPU dell'8B Q8_0, oggi stimata: va misurata su una GPU da 12 GB o più (la RTX 4090).
- Il tipo dei commit: l'8B scrive `feat` anche per le correzioni.
- `feat` o `fix`: una domanda separata al modello, da misurare sulla GPU.
- L'1.7B: corpi ancora deboli su due commit su 12; il consiglio lo propone solo senza GPU.
- Lo scope suggerito dal profilo quando le cartelle sono condivise.
- Una misura su una GPU AMD o Intel dedicata, e sul Mac con Metal. Qui c'era solo NVIDIA.
