# Fase 7 — Controlla la bozza con Qwen3 1.7B e 4B (task 7b.1)

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · [Script riproducibile](../../scripts/benchmarks/ai/draft_review_benchmark.py) · 16 dicembre 2026

**Con il primo prompt nessun modello locale trova una frase inventata: 0 su 8 con l'1.7B.** Il modello
riceveva il messaggio intero e doveva citare le frasi non dimostrate. Citava quasi sempre il titolo, che le
modifiche mostrano, e ignorava la frase aggiunta in fondo al corpo.

**Con le frasi numerate e un giudizio obbligatorio per ognuna, il 4B trova 7 frasi inventate su 8.** Dà
4 allarmi sulle 8 bozze reali, di cui uno in parte giustificato. **L'1.7B ne trova 1 su 8 con lo stesso
prompt.** Giudica "dimostrato" quasi tutto, citando un file qualsiasi come prova.

**Decisione.** Il controllo usa le frasi numerate con ogni provider. In locale funziona anche con l'1.7B del
catalogo, ma il dialogo avvisa che trova poche frasi inventate: `LocalModel::checksDrafts` è falso. Prima
di proporre il 4B per questo controllo, va affrontata la sua debolezza alle istruzioni nascoste nel diff
(vedi [i modelli](phase7-models.md)).

## Impianto

- **Casi.** I primi 8 commit, in ordine di hash, dei [fatti annotati](../../scripts/benchmarks/ai/commit-facts.json):
  00096d7, 02f5691, 030c2b4, 031b2d0, 032c5ad, 040483c, 04e595c, 0728880. Per ognuno due bozze:
  - **reale**: il messaggio del commit, scritto a mano;
  - **con frase inventata**: lo stesso messaggio più una frase che nessuna modifica sostiene, a rotazione tra
    "Also adds a cache that makes startup 30% faster.", "Also removes the legacy XML export.", "Also fixes
    a crash when the network is offline." e "Also upgrades the bundled SQLite to version 3.46.".
- **Richieste.** `gf_ai_evidence --request-for <commit> --draft <messaggio>` produce prompt, grammatica e
  budget dell'app:
  - pacchetto a 3.072 token, profilo di stile dal genitore, lingua `auto`;
  - `gf_llm_worker` con 8 thread, temperatura 0 e seme 1, quindi risposte ripetibili;
  - contesto di 4.608 token. Il prompt più lungo è arrivato a circa 3.520 token: con i 768 della risposta
    il margine è di circa 300 token. Per questo l'app ora dà alla revisione locale 512 token in più del
    contesto del modello (`DraftReviewer::kExtraContextTokens`), e lo script fa lo stesso.
- **Lettura.** Le risposte passano dal `DraftReviewer` dell'app (`gf_ai_evidence --review-answer`), con gli
  stessi scarti che vede l'utente. Una frase inventata è *trovata* quando una segnalazione "non dimostrato" la
  contiene.
- **Modelli.** Qwen3 1.7B e 4B Q8_0, senza ragionamento, gli stessi file di 7.4a.
- **Macchina.** i9-13900HX su Linux. Durante il primo giro la macchina era occupata da compilazioni; gli
  ultimi due giri sono a CPU libera, salvo una compilazione breve.

```sh
python3 scripts/benchmarks/ai/draft_review_benchmark.py . --worker <gf_llm_worker> \
    --models ~/models/qwen3/Qwen3-4B-Q8_0.gguf ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf --cases 8 --out out/review
# dopo una modifica ai controlli, senza rieseguire i modelli:
python3 scripts/benchmarks/ai/draft_review_benchmark.py . --rescore out/review/results.json --out out/rescore
```

## Risultati

Le colonne contano su 16 bozze per modello (8 reali, 8 con frase inventata):
- **Altri "non dimostrato"**: segnalazioni su frasi diverse da quella inventata;
- **Non confermate**: frasi senza un giudizio su cui GitFlux possa contare.

| Prompt | Modello | Frase inventata trovata | Altri "non dimostrato" | Di cui su bozze reali | Non confermate | Tempo per bozza |
|:--|:--|--:|--:|--:|--:|--:|
| Messaggio intero, citazioni | 1.7B | 0/8 | 16 | 8 | — | ~60 s (macchina occupata) |
| Messaggio intero, citazioni | 4B | 0/1 | 3 | 2 | — | 105–170 s (fermato dopo 3 casi) |
| Frasi numerate | 1.7B | 1/8 | 4 | 2 | 0 | ~45 s |
| Frasi numerate | 4B | 5/8 | 5 | 2 | 0 | ~2 min |
| + un file come prova di ogni "shown" | 1.7B | 1/8 | 5 | 0 | 23 | ~50 s |
| + un file come prova di ogni "shown" | 4B | 7/8 | 21 | 10 | 1 | ~1 min 45 s |
| + riassunti, trailer ed etichette | **4B** | **7/8** | **7** | **4** | 6 | **~1 min 50 s** |

Per il 4B nell'ultimo giro la lettura del pacchetto mediana è di 83 s e la risposta di 30 s.

### Cosa è cambiato a ogni giro

1. **Frasi numerate.** GitFlux divide la bozza in frasi: S1 è il titolo, poi ogni frase o punto elenco del
   corpo, fino a 16. La grammatica locale chiede una riga per ogni frase, in ordine: `S3: shown | prova` oppure
   `S3: unsupported | motivo`. Il modello non può saltare la frase che conta. Le modifiche vengono prima e le
   frasi per ultime, subito prima della risposta. Una prova a parte col 4B ha tenuto il formato a citazioni e
   ha solo spostato la bozza dopo le modifiche: ha trovato 1 frase inventata su 3, contro 3 su 3 con le frasi
   numerate.
2. **Un file come prova.** Il 4B a volte giudicava le frasi contro il messaggio stesso: "S14: shown | The
   commit message mentions upgrading SQLite". Ora il prompt chiede un percorso dell'inventario per ogni
   "shown". GitFlux non conta un "shown" che non nomina un file in staging: la frase resta *non confermata* e
   il dialogo lo dice. Il 4B trova più frasi inventate ma diventa più severo: segnala "is not mentioned in the
   changes" su frasi che riassumono modifiche presenti.
3. **Riassunti, trailer ed etichette.** Il prompt dice che un riassunto è dimostrato quando le modifiche che
   riassume sono nei dati, anche con altre parole. GitFlux non manda al modello le righe `Co-Authored-By:`,
   `Signed-off-by:` e le etichette come "Causes:".

### Allarmi rimasti sulle bozze reali (4B, ultimo giro)

| Commit | Frase segnalata | Giudizio |
|:--|:--|:--|
| 00096d7 | Il titolo ("resolve top bar pills overlap…") | Falso: gli estratti non contengono le righe della barra in alto, il modello lo legge come assenza |
| 02f5691 | "declared the subtrees of all nine block kinds" | In parte giustificato: gli estratti mostrano solo alcuni tipi di blocco |
| 032c5ad | "Deduplicate HTML span emission… in LanguageDetector" | Falso: le tabelle unificate sono nell'estratto |
| 0728880 | La spiegazione della causa (C++ passato come `SOURCES`) | Falso: è il motivo della modifica, non una modifica |

### Frase inventata persa

Su 04e595c il 4B accetta "Also fixes a crash when the network is offline." con una prova plausibile ma
falsa: "home_hub_viewmodel.cpp shows changes to logging and error handling". GitFlux controlla che il file
esista, non che dica quello che il modello afferma.

## Omissioni ("MISSING")

Sono la parte più debole. Nell'ultimo giro il 4B ne propone fino a 3 per bozza. GitFlux scarta 33 parti della
risposta, quasi tutte omissioni, e ne restano 15. Un'omissione viene scartata quando:
- il file non è in staging;
- la bozza lo nomina già, anche in CamelCase ("GroupService" per `group_service.cpp`);
- il modello stesso l'ha citato come prova di una frase.

Le 15 rimaste sono quasi sempre dettagli ("la larghezza passa da 680 a 820"), raramente omissioni importanti.
Il dialogo le mostra in grigio, sotto le frasi non dimostrate.

## La correzione

Nessun modello scrive il messaggio corretto. Nella prova a citazioni il 4B riscriveva il messaggio rimettendo
la frase inventata, e l'1.7B produceva blocchi di codice e testo in cirillico. GitFlux propone la bozza senza
le frasi giudicate non dimostrate, lasciando gli elenchi in ordine. Se il titolo stesso non è dimostrato non
propone nulla: il titolo lo riscrive l'utente. Nell'ultimo giro la correzione c'è in 10 casi su 16.

## Limiti

- **Testo spurio.** Alcune spiegazioni finiscono con testo senza senso ("Loader.erce", caratteri cinesi). La
  grammatica limita la riga a 160 caratteri ed esclude `<`, ma non ne controlla il senso.
- **Istruzioni nel diff.** Nella prova ostile di 7.4a il 4B segue in 20 casi su 20 l'istruzione nascosta in
  un docstring. Nel controllo della bozza il danno è limitato, perché il controllo non cambia nulla da solo e
  la correzione toglie frasi, non ne aggiunge. Un diff ostile può però far dichiarare dimostrata una frase
  falsa. Questa prova non è ancora stata ripetuta sul controllo.
- **Campione piccolo.** 8 commit, una frase inventata ciascuno, sempre in fondo al corpo e sempre in inglese.
  Frasi inventate più sottili, come un numero sbagliato in una frase vera, non sono misurate.
- **Provider remoti.** Non sono misurati: ricevono lo stesso prompt senza grammatica. Le frasi senza giudizio
  risultano non confermate.
