# Fase 7 — Selezione degli estratti e stile su due cronologie Git

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · [Script riproducibile](../../scripts/benchmarks/ai/context_benchmark.py) · 14 dicembre 2026

**A 3.072 token la rotazione semplice conserva 28 fatti su 36 nei 18 commit riservati.** Il nuovo
selettore per istruzioni passa da 0/4 a 4/4 sul watcher usato per svilupparlo, ma sui casi riservati
si ferma a 24/36. Nessuna strategia copre tutti i fatti essenziali. La ricerca sul selettore resta aperta.

**La stessa rotazione con il percorso scritto una volta per file sale a 29/36 e non perde nessun fatto.**
Mantiene ordine e frammenti, riduce solo i token dei percorsi ripetuti. Sul watcher passa da 0/4 a 2/4
a 3.072 token. Nelle misure lessicali, commit per commit, perde rispetto alla rotazione solo in 3 casi
su 904 negli identificatori di B e in nessun caso su GitFlux o sulle parole dei titoli.
È la nuova base proposta per il prototipo. Con 18 casi, un fatto in più non dimostra un miglioramento
generale. Conta che la variante non perda prove a parità di token.

Nei 904 commit di B con identificatori misurabili e spazio insufficiente per tutti gli estratti,
la copertura lessicale è del **78,2%** per la priorità ai simboli, **73,9%** per la strategia mista,
**68,5%** per la rotazione e **61,8%** per le istruzioni. Il compito di un selettore è conservare le
prove di un comportamento. Il recupero dei nomi aiuta a diagnosticare perdite, ma non basta a valutarlo.

## Prova principale · 18 commit e 36 fatti

Prima di modificare i selettori sono stati riservati 18 commit di GitFlux diversi dal watcher. Fra
i commit senza merge con almeno due file e almeno un percorso `.cpp`, `.hpp` o `.qml`, si prendono
i primi sei in ordine di SHA completo per ciascuna fascia di righe aggiunte più rimosse. A regole
fissate, la lettura delle patch integrali ha permesso di annotare due fatti per commit prima di
misurare i risultati. [Le annotazioni](../../scripts/benchmarks/ai/commit-facts.json) indicano descrizione, nome del file univoco
nel diff e numeri delle righe aggiunte nella revisione.

| Strategia | 80–249 righe | 250–799 righe | 800–2.500 righe | Fatti su 36 | Commit con entrambi i fatti | Commit senza fatti completi |
|:--|--:|--:|--:|--:|--:|--:|
| Rotazione | 12 | 10 | 6 | 28 | 12 | 2 |
| Rotazione, percorso unico | 12 | 11 | 6 | **29** | 13 | 2 |
| Simboli | 12 | 10 | 3 | 25 | 11 | 4 |
| Mista | 12 | 7 | 4 | 23 | 9 | 4 |
| Istruzioni | 12 | 7 | 5 | 24 | 9 | 3 |

I sei commit più piccoli non distinguono i metodi. I fatti che decidono il confronto sono quindi 24,
in 12 commit. Una differenza di tre o quattro fatti non basta per ordinare le strategie. Il campione
dice che nessuna alternativa ha superato la rotazione, non che la rotazione sia la migliore in generale.
La variante con percorso unico è stata proposta dopo aver visto i risultati, ma non cambia la scelta
delle prove. Aggiunge `02f5691` al secondo fatto e mantiene tutti gli altri.

Il controllo confronta il testo delle righe aggiunte nel file indicato, ignorando gli spazi iniziali
e finali. Richiede tutte le righe annotate. Non riconosce prove equivalenti e può accettare una riga
identica presente altrove nello stesso file. La verifica del significato resta manuale. I sei casi
più piccoli non distinguono i metodi. Nei commit `030c2b4` e `0aaca7a` nessuno conserva un fatto completo.

**Sei fatti sfuggono a tutti i metodi, compresa la variante con percorso unico.** In tutti e sei i casi le righe necessarie erano
tra i candidati prima del taglio e ciascun metodo ha incluso altre righe del file giusto. Per esempio,
in `0aaca7a` ogni pacchetto contiene da 125 a 178 righe aggiunte del file che analizza gli script.
Nessuno conserva insieme le tre righe che distinguono PowerShell, shell POSIX e batch. Per questi
casi conviene provare a collegare i rami della stessa decisione dentro il file e misurare quali
altre prove si perdono a parità di budget. Anche scegliendo a posteriori il metodo migliore per
ogni singolo fatto, la copertura si fermerebbe a 30/36.

### Ampiezza e profondità dei fatti

[Una classificazione separata](../../scripts/benchmarks/ai/commit-fact-kinds.json) distingue due tipi di fatto senza modificare
le annotazioni. Un fatto di **profondità** si dimostra in un'unica unità locale: una condizione con la
sua conseguenza, una dichiarazione con le proprietà vicine o i rami adiacenti della stessa decisione,
entro dieci righe. Un fatto di **ampiezza** richiede righe in unità distinte, per esempio due punti di
chiamata, due casi di test o la firma di una funzione e un ramo interno. Ogni voce riporta il motivo.
La classificazione è stata fatta dopo aver visto i risultati, da un solo annotatore.

| Strategia | Profondità su 30 | Ampiezza su 6 |
|:--|--:|--:|
| Rotazione | 24 | 4 |
| Rotazione, percorso unico | **25** | 4 |
| Simboli | 21 | 4 |
| Mista | 20 | 3 |
| Istruzioni | 21 | 3 |

L'ipotesi che la rotazione vinca grazie ai fatti di ampiezza non regge. Il campione contiene solo
sei fatti di ampiezza e il divario si forma soprattutto sulla profondità: 24 contro 21 per le
istruzioni. Il selettore per istruzioni ordina le unità per priorità dentro ogni file e favorisce i
sorgenti rispetto a intestazioni, test e file di build. Probabilmente spende così il budget sulle
condizioni più ricche e lascia fuori righe semplici ma decisive. Per esempio perde la voce di build
di `09a5f30`, che la rotazione conserva.
Dei sei fatti persi da tutti, quattro sono di profondità: `031b2d0`, `0935238`, `030c2b4` e i tre rami
di `0aaca7a`. I due restanti sono di ampiezza, in `030c2b4` e `0aaca7a`. Il prossimo esperimento
dovrebbe mantenere l'ordine della rotazione e allargare soltanto l'unità, unendo condizioni e rami
adiacenti, invece di riordinare le prove per priorità.

I 18 commit facevano già parte dei conteggi aggregati iniziali. Le annotazioni erano riservate
rispetto alle nuove regole. Sono casi di un singolo progetto, scelti per dimensione e tipo di file,
senza un secondo valutatore. D'ora in poi usarli come regressione e riservare nuovi casi per verificare
eventuali modifiche nate da questi risultati.

## Motore C++ · task 7.2a

Il motore dell'app (`StagedEvidenceService`) riproduce la rotazione con percorso unico. Il programma
`gf_ai_evidence` stampa il pacchetto di un commit e [`engine_harness.py`](../../scripts/benchmarks/ai/engine_harness.py)
lo verifica con il tokenizer reale. La selezione usa la stima dell'app, non il tokenizer.

| Misura a 3.072 token | Base Python | Motore C++ |
|:--|--:|--:|
| Fatti su 36 | 29 | **29** |
| Profondità su 30 / ampiezza su 6 | 25 / 4 | 25 / 4 |
| Commit con entrambi i fatti | 13 | 13 |
| Token reali del pacchetto più grande | 3.072 | 3.055 |
| Gruppi del watcher a 1.024 / 3.072 / 8.192 token | 0 / 2 / 4 | 0 / 2 / 4 |

**Stima dei token.** Il motore divide il testo come la pre-tokenizzazione di Qwen3 e assegna a ogni
pezzo un costo: una parola `1 + (lunghezza − 3) / 5`, un simbolo isolato 1, una sequenza di simboli
`1 + lunghezza / 4`, una cifra 1, uno spazio `1 + lunghezza / 64`. I coefficienti vengono da una
ricerca a griglia sugli estratti e sugli inventari dei 300 commit senza merge prima di `651c83ef470a`,
63.601 testi. A gruppi di circa 3.000 token reali, il rapporto tra conteggio reale e stima ha mediana
0,949 e massimo 0,998. Altre lingue e altri modelli richiedono una nuova calibrazione.

```sh
cmake --build build/qt-linux --target gf_ai_evidence
python3 scripts/benchmarks/ai/engine_harness.py . "$TOKENIZER" --binary build/qt-linux/gf_ai_evidence
```

Lo script termina con errore se un pacchetto supera il budget o se i fatti scendono sotto 29.

## 1. Campione e limiti

Due cronologie locali congelate durante la prova. Per GitFlux la base è `651c83ef470a`. Per il
secondo progetto, indicato come **B**, si riportano dati aggregati senza pubblicare percorsi,
messaggi, sorgenti o identificativi. B ha 2.664 commit raggiungibili dalla revisione scelta. Esclusi
147 merge, restano 2.517 commit, incluso quello iniziale. Si confronta ogni commit con il genitore,
il primo con l'albero vuoto. Le due colonne recenti sono sottoinsiemi delle rispettive cronologie.

| Misura | GitFlux completo | B completo | GitFlux ultimi 100 | B ultimi 100 |
|:--|--:|--:|--:|--:|
| Commit senza merge | 484 | 2.517 | 100 | 100 |
| Con un solo file | 57 | 425 | 10 | 59 |
| Mediana dei file | 6 | 5 | 7 | 1 |
| Massimo dei file | 244 | 26.197 | 89 | 26 |
| Prefisso `tipo:` oppure `tipo(scope):` | 481 | 1.927 | 100 | 100 |
| Con scope secondo la stessa regola | 468 | 1.809 | 95 | 67 |
| Con corpo | 390 | 1.943 | 97 | 14 |
| Inventario in token, mediana | 84 | 69 | 95 | 14,5 |
| Inventario in token, 95° percentile | 464 | 482 | 473 | 349 |
| Inventario in token, massimo | 3.917 | 730.280 | 1.334 | 565 |

Il numero di righe del progetto dice poco sul costo del singolo commit. In B **nove** inventari
superano 4.096 token e sei superano anche 8.192. La [prima misura](phase7-commit-context.md) sui
100 commit di GitFlux aveva un massimo di 4.352 **byte**. È improprio estenderlo agli altri progetti
o confondere byte e token. Il motore dovrà censire i file in locale a blocchi, conservare contatori e
aggregare per componente quando il dettaglio supera lo spazio disponibile.

L'inventario usa `--numstat -z`, sostituendo i NUL con a capo per contare i token. Per il confronto
tra estratti si saltano le patch oltre 1.000 file, 50.000 righe aggiunte e rimosse o 8 MiB.
In B due superano la soglia per file e una quella per byte. In GitFlux due superano la soglia per righe.
Restano **2.514** e **482** patch. Sono limiti del banco di prova. I casi esclusi restano nel conteggio
degli inventari e dello stile.

Per i due inventari di B oltre 1.000 file abbiamo misurato separatamente un formato ridotto con
totali per stato Git, fino a otto cartelle di primo livello ordinate per righe cambiate e i tre file
più modificati per ciascuna. I file alla radice costituiscono un gruppo. Il conteggio include i percorsi
nel pacchetto locale della prova. Lo script restituisce solo aggregati.

| File totali | Aggiunti | Modificati | Eliminati | File nel gruppo più numeroso | Token della sintesi |
|--:|--:|--:|--:|--:|--:|
| 26.197 | 26.191 | 6 | 0 | 26.182 | 248 |
| 26.191 | 5 | 6 | 26.180 | 26.180 | 263 |

Il volume è quasi identico ma la direzione è opposta. Il primo caso è compatibile con un'importazione
massiva. La provenienza dei file richiede riscontri ulteriori.

## 2. Cosa misuriamo

I selettori vedono solo la patch e l'inventario. Il messaggio storico interviene nel calcolo
del punteggio. Si tolgono prefisso, riferimenti esterni riconoscibili e termini già presenti nei
percorsi. Due misure complementari evitano di premiare una strategia soltanto perché è stata
costruita per trovare identificatori.

- **Identificatori tecnici** nel titolo e nel corpo. Il criterio approssimativo cerca parole ASCII
  di almeno quattro caratteri con passaggio da minuscola a maiuscola, cifra o trattino basso.
- **Parole del titolo** di almeno cinque lettere ASCII, separando anche le parti dei nomi in camel case
  ed escludendo alcune parole comuni. È una misura esplorativa, sensibile alla lingua e alle parafrasi.

Per ciascuna misura contiamo una sola volta ogni termine per commit. Il denominatore comprende i
termini citati che compaiono anche nelle righe aggiunte o rimosse ammesse **prima** della selezione.
Il numeratore conta quanti di questi rimangono negli estratti. Le percentuali aggregano i termini,
quindi un messaggio ricco di riferimenti pesa di più. Un commit senza corrispondenze resta fuori
da quella misura. Le due popolazioni si sovrappongono.

| Riferimenti | Candidati nei messaggi | Presenti negli estratti disponibili | Commit valutabili |
|:--|--:|--:|--:|
| B, identificatori | 11.021 | 8.533 | 1.484 su 2.514 |
| B, parole del titolo | 8.414 | 5.019 | 2.096 su 2.514 |
| GitFlux, identificatori | 2.541 | 2.068 | 347 su 482 |
| GitFlux, parole del titolo | 2.038 | 1.177 | 424 su 482 |

I termini rimasti fuori dal denominatore potrebbero dipendere da motivazioni note solo all'autore,
testo filtrato o semplice differenza di lessico. A 3.072 token la strategia per simboli recupera
7.188 identificatori su 8.533 disponibili in B. Sul totale degli 11.021 candidati nei messaggi la
quota è il **65,2%**. Nessuna delle due percentuali equivale alla quota di affermazioni vere.

### Strategie a parità di token

I limiti riguardano il solo pacchetto di dati, inclusi nomi dei file e inventario, esclusi istruzioni,
formato della chat e risposta. Si usa il [tokenizer di Qwen3 0.6B](https://huggingface.co/Qwen/Qwen3-0.6B/blob/main/tokenizer.json)
senza inferenza. Oltre un terzo del limite, l'inventario dettagliato lascia posto ai totali di file
e righe nel prototipo. Lo script riconta il pacchetto finale.

Le prime tre strategie usano sequenze contigue di righe cambiate, fino a 320 caratteri per frammento
esclusi i separatori, e ripetono il percorso a ogni estratto.
Si tralasciano righe più lunghe e alcuni percorsi sensibili o generati. Questi filtri servono unicamente
alla prova offline. Il codice dell'app dovrà verificare la privacy anche sui metadati.

1. **Rotazione** — un estratto per file a ogni giro, nell'ordine del diff.
2. **Simboli** — prima gli estratti con più identificatori distinti, aggiungendo due punti se includono
   sia rimozioni sia aggiunte. Ordinare i file per punteggio massimo e continuare a ruotarli.
3. **Mista** — per ogni file alternare ordine originale e priorità, con sei punti aggiuntivi per
   alcune condizioni o asserzioni. Questa variante è stata introdotta dopo l'esame dei primi risultati
   e del watcher. Resta esplorativa e va riconfermata su casi indipendenti.
4. **Rotazione con percorso unico** — stesso ordine e stessi frammenti della rotazione. Il percorso
   compare una volta per file e gli estratti successivi dello stesso file sono separati da `--`.
   Il pacchetto finale raggruppa gli estratti per file. Misurata a 3.072 token nella prova lessicale
   e a tutti i limiti nei controlli mirati.
5. **Istruzioni** — [prototipo](../../scripts/benchmarks/ai/context_selection.py) che tiene insieme alcune condizioni, le prime
   conseguenze, le definizioni vicine e le righe di continuazione, fino a 379 caratteri per gruppo.
   Usa regole testuali, senza un parser del linguaggio. Privilegia condizioni, valori, assegnazioni,
   chiamate e sostituzioni. Filtra il preambolo C++ salvo modifiche limitate a esso. Il percorso
   compare una volta per file e l'eventuale didascalia `@@` costa token ma non dà punti. Il metodo
   è stato affinato sul watcher. La prova lessicale conserva gli stessi denominatori delle altre strategie.

## 3. Risultati

### Quando lo spazio non basta · 3.072 token

Il campione comune comprende i casi in cui la rotazione non riesce a includere tutti i frammenti.
Ogni terna indica **vittorie / parità / sconfitte** rispetto alla rotazione, contando per ogni commit
i termini recuperati. Le percentuali pesano ogni termine, le terne pesano ogni commit una sola volta.

| Campione | Commit | Rotazione | Rotazione, percorso unico | Simboli | Mista | Istruzioni |
|:--|--:|--:|--:|--:|--:|--:|
| B, identificatori | 904 | 68,5% | 71,9% · 126 / 775 / 3 | 78,2% · 335 / 478 / 91 | 73,9% · 241 / 567 / 96 | 61,8% · 133 / 477 / 294 |
| B, parole del titolo | 1.113 | 88,5% | 89,8% · 34 / 1.079 / 0 | 82,6% · 78 / 847 / 188 | 87,9% · 58 / 988 / 67 | 80,4% · 63 / 818 / 232 |
| GitFlux, identificatori | 209 | 74,4% | 77,7% · 37 / 172 / 0 | 80,5% · 64 / 116 / 29 | 76,9% · 40 / 145 / 24 | 69,6% · 31 / 108 / 70 |
| GitFlux, parole del titolo | 237 | 85,5% | 87,1% · 11 / 226 / 0 | 77,5% · 22 / 150 / 65 | 84,6% · 19 / 196 / 22 | 78,4% · 25 / 152 / 60 |

Il percorso unico migliora la rotazione su tutte e quattro le misure quasi senza sconfitte. Sugli
identificatori la priorità ai simboli resta avanti, ma perde nei fatti annotati e nelle parole dei titoli.
Sull'intero campione a 3.072 token il percorso unico porta gli identificatori di B dal 77,2% al 79,7%
e le parole dei titoli dal 93,8% al 94,5%. Su GitFlux passa dall'80,8% all'83,2% e dal 91,5% al 92,4%.

### Misura iniziale su tutte le patch valutabili

| Cronologia e misura | Token | Rotazione | Simboli | Mista |
|:--|--:|--:|--:|--:|
| B, identificatori | 1.024 | 51,2% | 58,3% | 53,3% |
| B, identificatori | 3.072 | 77,2% | 84,2% | 81,1% |
| B, identificatori | 8.192 | 92,4% | 96,4% | 95,1% |
| B, parole del titolo | 1.024 | 84,4% | 74,2% | 83,5% |
| B, parole del titolo | 3.072 | 93,8% | 90,7% | 93,5% |
| B, parole del titolo | 8.192 | 98,3% | 97,2% | 98,1% |
| GitFlux, identificatori | 3.072 | 80,8% | 85,3% | 82,6% |
| GitFlux, parole del titolo | 3.072 | 91,5% | 86,8% | 91,0% |

A 3.072 token la strategia per simboli copre tutti gli identificatori disponibili in **1.065**
commit di B, la mista in **1.013**, la rotazione in **955**. Se si considerano solo i 904 commit
in cui la rotazione deve scartare almeno un estratto, la copertura degli identificatori scende
rispettivamente a 78,2%, 73,9% e 68,5%. I piccoli diff alzano la media.

Negli ultimi 100 commit di B solo **13** permettono di misurare gli identificatori, contro **90**
per le parole del titolo. A 3.072 token la rotazione e la mista conservano entrambe 16 identificatori
su 18 e 228 parole su 235. La priorità ai simboli ne conserva 13 e 221. Per i messaggi brevi
il vantaggio generale della priorità ai simboli può dunque sparire.

**Scelta dopo la verifica** — Usare la rotazione con percorso unico come base del prototipo e la
rotazione semplice come riferimento storico. Mantenere la possibilità di indicare un blocco importante. Prima di adottare una sostituzione misurare l'effetto sul campione annotato e
controllare i comportamenti su nuovi casi tenuti separati.

### Controllo sul watcher di GitFlux

Il commit `f5d38fa` aggiunge 13 file e modifica `CMakeLists.txt`, con 1.313 righe aggiunte e nessuna
rimossa. Il bonus per le coppie prima/dopo non scatta mai. Il test cerca quattro gruppi di espressioni
nelle modifiche dei rispettivi sorgenti. Corrispondenze nella documentazione o nei test non sono
sufficienti. I gruppi riguardano
i due valori predefiniti, la condizione `quietElapsed || maxWindowElapsed`, il raggruppamento per
repository e l'esclusione di oggetti e log Git.

| Token | Rotazione | Rotazione, percorso unico | Simboli | Mista | Mista con filtro e pesi | Anche percorso unico per file | Istruzioni |
|--:|--:|--:|--:|--:|--:|--:|--:|
| 1.024 | 0/4 | 0/4 | 0/4 | 0/4 | 0/4 | 0/4 | 3/4 |
| 3.072 | 0/4 | 2/4, valori e repository | 0/4 | 0/4 | 0/4 | 1/4 | **4/4** |
| 8.192 | 2/4 | 4/4 | 1/4 | 3/4 | 3/4 | 4/4 | 4/4 |

Il primo intervento filtra `#include`, `#pragma once` e dichiarazioni di namespace, assegnando pesi
4, 3, 2 e 1 rispettivamente a sorgenti e altri file, intestazioni, test e tipi documentali o di build.
Il secondo compatta i percorsi e recupera il raggruppamento per repository. La variante per istruzioni
cambia anche raggruppamento, ordine, presentazione e priorità. Non si può attribuire il progresso
a una singola modifica.

A 3.072 token quest'ultima conserva nello stesso estratto i confronti con il primo e l'ultimo evento,
`quietElapsed || maxWindowElapsed` e l'aggiunta del gruppo alla lista pronta. È un riscontro più forte
del solo nome della funzione. Il controllo automatico continua a usare i quattro gruppi originali per
consentire il confronto. Zero gruppi completi può comunque significare che alcune righe sono presenti.

## 4. Quanto passato usare per lo stile

Per ciascuno degli ultimi 100 commit senza merge si parte dal suo genitore e si predice, con la
maggioranza stretta dei messaggi precedenti, se il commit avrà uno scope e se conterrà un corpo.
La parità predice assenza. Si escludono merge, commit in esame e discendenti. Si misura la presenza
dello scope, senza provare a indovinarne il valore. La tabella riporta previsioni corrette su 100.

| Storia disponibile | B, scope | B, corpo | GitFlux, scope | GitFlux, corpo |
|:--|--:|--:|--:|--:|
| 20 precedenti | 90 | 83 | 95 | 97 |
| 50 precedenti | 75 | 86 | 95 | 97 |
| 100 precedenti | 67 | 86 | 95 | 97 |
| Tutta la storia precedente | 67 | 14 | 95 | 97 |

In B un corpo compare in 1.943 commit su 2.517, ma solo in 14 degli ultimi 100. Prevederne sempre
l'assenza otterrebbe già 86/100. Le finestre 20 e 50 sono state scelte sul campione osservato.
Il dato segnala il rischio di usare tutta la storia quando lo stile cambia. Non dimostra che siano
necessarie due finestre.

### Prevedere il valore dello scope

Per ogni commit leggiamo i 50 precedenti raggiungibili dal genitore, escludendo i merge. Il peso
decresce linearmente da 50 a 1. La maggioranza ponderata predice presenza di corpo e scope. Per il
valore confrontiamo lo scope più frequente a parità di pesi con un voto che moltiplica il peso per
8 in presenza di file condivisi, 4 per una cartella immediata comune, 2 per la stessa cartella di primo
livello, altrimenti 1. Si prende solo il fattore maggiore. Vince il più recente a parità di voti.
È richiesto lo scope completo, comprese le virgole. Il selettore conosce i percorsi del commit in esame
ma solo i messaggi dei suoi predecessori.

| Finestra di verifica | Corpo corretto su 100 | Presenza scope su 100 | Scope già osservato | Valore per frequenza | Valore con percorsi | Presenza e valore corretti su 100 |
|:--|--:|--:|--:|--:|--:|--:|
| B, ultimi 100 | 86 | 85 | 67/67 | 67/67 | 67/67 | 85 |
| B, 100 precedenti | 76 | 100 | 97/100 | 95/100 | 95/100 | 95 |
| GitFlux, ultimi 100 | 97 | 95 | 64/95 | 13/95 | 22/95 | 22 |
| GitFlux, 100 precedenti | 99 | 98 | 59/98 | 10/98 | 15/98 | 15 |

Le frazioni considerano solo i commit che avevano uno scope. L'ultima colonna include anche i casi
in cui ometterlo è corretto. In B i percorsi non migliorano il riferimento. In GitFlux, sugli ultimi
100 commit, correggono dieci previsioni e ne peggiorano una. Per 31 dei 95 titoli con scope il valore
non compare neppure nei 50 messaggi disponibili. Evitare di forzare un valore. La finestra unica è una
proposta semplice da verificare su altri progetti, senza attribuirle un vantaggio generale.

## 5. Riproduzione

Prova eseguita su Linux, Git 2.53.0, Python 3.14.4 e `tokenizers==0.22.2` in un ambiente separato
dall'app. Occorre un clone locale completo. Preparare [`tokenizer.json` alla revisione usata](https://huggingface.co/Qwen/Qwen3-0.6B/blob/c1899de289a04d12100db370d81485cdf75e47ca/tokenizer.json).
Lo script verifica SHA-256 e non scarica modelli. La prova sulla cronologia produce conteggi
aggregati in JSON. I due controlli mirati su GitFlux restituiscono l'esito delle singole verifiche.
Dalla radice di GitFlux, indicando il percorso del tokenizer nella variabile `TOKENIZER`, eseguire

```sh
python3 scripts/benchmarks/ai/context_benchmark.py . "$TOKENIZER" --rev 651c83ef470a
python3 scripts/benchmarks/ai/context_benchmark.py . "$TOKENIZER" --watcher-only
python3 scripts/benchmarks/ai/context_benchmark.py . "$TOKENIZER" --facts-only
python3 scripts/benchmarks/ai/context_benchmark.py "$REPO" "$TOKENIZER" --rev "$REV"
```

Nell'ultima riga `REPO` e `REV` individuano il clone e la revisione da confrontare. Le chiavi `history`
e `recent` separano cronologia completa e ultimi 100 commit. `backtest` riporta la previsione dello
stile e `weighted_style` la finestra ponderata, con gli scostamenti 0 e 100. Per ogni limite, `all`
indica gli identificatori e `titles` le parole dei titoli. `partial` e `titles_partial` indicano i casi
incompleti in rotazione. Dividere i conteggi di `rotation`, `ranked`, `balanced` e `structured` per
`anchors` del gruppo corrispondente; `compact` è la rotazione con percorso unico. Con zero riferimenti
il dato è indisponibile. `--facts-only` restituisce in `cases` due valori booleani per strategia e commit,
nell'ordine delle annotazioni GitFlux. `summary` somma i fatti per strategia, per tipo e per commit
coperto per intero, usando [la classificazione](../../scripts/benchmarks/ai/commit-fact-kinds.json). `kinds` riporta i totali per tipo.

Lo script di ricerca legge la cronologia intera anche per confrontare le finestre temporali e può
usare molta memoria. L'app dovrà leggere solo i dati necessari all'azione dell'utente. Il test non
misura inferenza, qualità dei messaggi generati, tempi di avvio, occupazione del modello o costo di
GitFlux con AI disattivata. Il confronto fra 0.6B, 1.7B e 4B rimane una prova successiva.
