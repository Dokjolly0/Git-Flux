# Git Flux — Benchmark icone UI (Windows)

> **Data esecuzione:** 30 novembre 2026
> **Sistema operativo:** Windows 11 Pro (build 26200)
> **CPU:** Intel Core i7-5930K @ 3.50 GHz (6 core / 12 thread) · **RAM:** 32 GB · **GPU:** AMD Radeon HD 5530
> **Build:** Release MSVC, Qt 6.6.2 (MSVC 2019 x64)
> **Strumento:** `gf_bench_ui_icons` (`tests/performance/ui_icon_bench.cpp`)

Obiettivo: misurare il costo delle icone dell'interfaccia (tempo e memoria) dopo il passaggio dalle emoji alle icone
Lucide, e confrontare le alternative di rendering, perché prestazioni e consumo di risorse sono l'obiettivo principale
del progetto.

**Esito in breve:** la prima versione (`FluxIcon` su SVG colorati con `IconImage`) usava **+22,8 MB** sulla finestra
principale rispetto alle emoji. Dopo il passaggio al **font a icone di Lucide** la finestra principale usa
**121,1 MB contro 125,6 MB delle emoji (−4,5 MB)** con un tempo di creazione equivalente (3,1 s in entrambi i casi).
Dettagli nella sezione 7.

> **Correzione.** Una versione precedente di questo documento riportava un avvio di 8,2 s con le emoji contro 3,0 s con
> Lucide. Era un errore di misura: l'albero QML delle emoji si trovava in `%TEMP%`, dove il caricamento dei file è
> ~5 s più lento (verificato alternando gli stessi alberi tra le due posizioni). Rimisurati dalla stessa cartella, i
> tempi di creazione sono uguali. Le misure di memoria non erano influenzate.

---

## 1. Metodo

- **Uno scenario per processo**: ogni misura parte da un processo nuovo, così cache di Qt e allocatore di uno scenario
  non falsano il successivo. Ogni combinazione è ripetuta **5 volte**; i valori riportati sono **mediane**.
- **Griglia di icone 16 px** (`Flow` + `Repeater`) con **1, 500 e 2000** icone, 12 icone diverse a rotazione.
  - *Costo fisso* = memoria privata aggiunta con 1 icona (moduli, plugin, font, cache caricati una volta).
  - *Costo per icona* = pendenza tra 500 e 2000 icone (`(Δ2000 − Δ500) / 1500`), quindi senza il costo fisso.
  - *Creazione* = dalla creazione del componente a tutte le immagini caricate; *frame* = primo frame presentato dopo.
- **Memoria** = *private bytes* del processo (`GetProcessMemoryInfo`), differenza prima/dopo la creazione della griglia.
- **Finestra principale**: `main.qml` con `AppBootstrap(":memory:")`, caricata con **lo stesso binario C++** da due
  alberi QML: quello attuale e quello del commit `04f1b0d` (ultimo prima delle icone Lucide, con le emoji).
  **Tutti gli alberi confrontati devono stare nella stessa cartella** (es. `build/bench_trees/`, non `%TEMP%`), con
  un'esecuzione di riscaldamento scartata per albero: la posizione da sola sposta la creazione di diversi secondi.

Scenari:

| Scenario | Cosa misura |
|---|---|
| `emoji` | `Text` con emoji (approccio precedente) |
| `mono` / `mono-colors` | `FluxIcon` a un colore (percorso `IconImage`), un colore / un colore diverso per icona |
| `duo` / `duo-colors` | `FluxIcon` a due colori (image provider), una coppia / una coppia diversa per icona |
| `iconimage` | *diagnostico*: `IconImage` nudo, senza il wrapper `FluxIcon` |
| `provider-mono` | *prototipo*: `Image` colorata dal provider C++ e condivisa dalla cache delle pixmap |
| `lean` | *prototipo*: wrapper leggero (niente `FluxTheme` per icona, una sola `Image` dal provider) |
| `font` | *prototipo*: font a icone di Lucide, un `Text` per icona (`GF_BENCH_FONT` = percorso di `lucide.ttf`) |

---

## 2. Risultati — griglia di icone (prima versione, `FluxIcon` su SVG)

| Scenario | Costo fisso | Memoria per icona | Creazione per icona | Frame per icona | 500 icone: creazione / frame / memoria |
|---|---:|---:|---:|---:|---|
| `emoji` (prima) | 5,0 MB | **7,5 KB** | 0,037 ms | 0,016 ms | 338 ms / 14 ms / 8,4 MB |
| `mono` (attuale) | 11,6 MB | **76,4 KB** | 0,274 ms | 0,093 ms | 235 ms / 48 ms / 50,5 MB |
| `mono-colors` | 11,6 MB | 76,2 KB | 0,258 ms | 0,092 ms | 216 ms / 47 ms / 50,7 MB |
| `duo` (attuale) | 11,6 MB | 66,5 KB | 0,307 ms | 0,021 ms | 214 ms / 11 ms / 44,2 MB |
| `duo-colors` | 11,7 MB | 67,1 KB | 0,335 ms | 0,018 ms | 272 ms / 40 ms / 52,7 MB |
| `iconimage` (diagnostico) | 11,8 MB | 42,1 KB | 0,049 ms | 0,056 ms | 109 ms / 101 ms / 33,3 MB |
| `provider-mono` (prototipo) | 11,5 MB | 31,1 KB | 0,047 ms | 0,013 ms | 97 ms / 22 ms / 26,3 MB |
| `lean` (prototipo) | 11,5 MB | 34,0 KB | 0,084 ms | 0,014 ms | 109 ms / 20 ms / 27,6 MB |
| **`font` (prototipo)** | **3,9 MB** | **8,2 KB** | 0,067 ms | 0,021 ms | 108 ms / 21 ms / 8,6 MB |

Provider (solo C++, senza QML): **133 µs** per icona 32 px (ricolorazione SVG **13 µs** + rendering `QSvgRenderer`).

## 3. Risultati — finestra principale (prima versione)

| Albero QML | Creazione | Primo frame | Memoria privata | Working set |
|---|---:|---:|---:|---:|
| Prima (emoji, `04f1b0d`) | ~~7.955 ms~~ (vedi correzione) | 284 ms | 125,7 MB | 147,4 MB |
| Ora (Lucide, `FluxIcon`) | 3.155 ms | 265 ms | **148,5 MB** | **162,8 MB** |

La creazione include anche `AppBootstrap::initialize()`, identico nei due casi. Il tempo delle emoji di questa
tabella è falsato dalla posizione dell'albero (`%TEMP%`); la memoria è valida.

---

## 4. Analisi

1. **`FluxIcon` attuale costa ~10× le emoji in memoria e ~7× in creazione per icona** (76 KB e 0,27 ms contro 7,5 KB
   e 0,04 ms). Sulla finestra principale vale **+22,8 MB di memoria privata (+18%)**.
2. Il costo viene da due parti:
   - **`IconImage` colora una copia dell'immagine per ogni istanza** (scenario `iconimage`: ~42 KB per icona da solo);
   - **il wrapper** aggiunge ~34 KB per icona (seconda `Image` sempre presente anche se inutilizzata, binding,
     oggetti per istanza).
3. **Il provider C++ con l'immagine condivisa** (`provider-mono`) dimezza la memoria (31 KB per icona) e rende
   creazione e frame ~5–7× più veloci, perché la cache delle pixmap di Qt condivide immagine e texture tra tutte le
   icone con lo stesso nome, colore e dimensione.
4. **Il font a icone** (`font`) torna esattamente al costo delle emoji (8,2 KB per icona) e ha anche il **costo fisso
   più basso** (3,9 MB, niente modulo SVG da caricare per le icone a un colore).
5. ~~L'avvio è più veloce con le icone Lucide~~: **errato**, era un effetto della posizione dell'albero QML (vedi la
   correzione in testa). Dalla stessa cartella la creazione della finestra principale è uguale (~3,1 s).
6. Le icone a due colori via provider costano ~130 µs la prima volta per combinazione nome/colori/dimensione, poi sono
   servite dalla cache: adatte a un uso mirato, non come percorso predefinito.

## 5. Raccomandazione (adottata, vedi sezione 7)

- **Icone a un colore → font a icone di Lucide**, ridotto ai soli glifi usati (subset con `fontTools`): stesso costo
  delle emoji, avvio veloce, colore dal tema tramite `Text.color`.
- **Icone a due colori → provider C++** come oggi, ma con il wrapper leggero (una sola `Image`, nessun elemento
  inutilizzato), usate solo dove serve.
- Obiettivo di verifica: finestra principale **≤ memoria della versione con le emoji** e creazione non peggiore di
  quella attuale.

## 6. Prototipi usati per l'analisi

Gli scenari `provider-mono`, `lean`, `font` e `mono-shared-theme` della tabella 2 erano prototipi per scegliere la
soluzione; sono stati rimossi dal benchmark dopo la decisione (restano nel commit `b28fc07`). `iconimage` resta come
riferimento del vecchio percorso SVG.

## 7. Risultati dopo il passaggio al font a icone

`FluxIcon` è ora un `Text` con un glifo di `icons/lucide-icons.ttf` (subset di **126 glifi, 44,6 KB**, contro 676 KB
del font completo), rendering in scala di grigi (`Text.QtRendering`). Le icone a due colori creano un
`FluxIconDuoImage` (provider C++) **solo quando servono**: le icone a un colore non hanno oggetti in più.

### Finestra principale

| Albero QML | Creazione | Primo frame | Memoria privata | Working set |
|---|---:|---:|---:|---:|
Rimisurata con tutti gli alberi in `build/bench_trees/` (1 esecuzione di riscaldamento + 5, mediana):

| Albero QML | Creazione | Primo frame | Memoria privata | Working set |
|---|---:|---:|---:|---:|
| Emoji (`04f1b0d`) | 3.139 ms | 296 ms | 125,6 MB | 148,3 MB |
| Lucide, font, catalogo in JS (`4073140`) | 3.311 ms | 279 ms | 121,9 MB | 145,7 MB |
| **Lucide, font, catalogo e utilità in C++ (attuale)** | **3.091 ms** | **261 ms** | **121,1 MB** | **144,7 MB** |

Obiettivo raggiunto: memoria **sotto** la versione con le emoji (−4,5 MB privata, −3,6 MB working set) e −27,4 MB
rispetto alla prima versione Lucide (148,5 MB); creazione **uguale** alle emoji, entro il rumore di misura.

### Griglia di icone

| Scenario | Costo fisso | Memoria per icona | Creazione per icona | Frame per icona | 500 icone: creazione / frame / memoria |
|---|---:|---:|---:|---:|---|
| `emoji` | 4,2 MB | 7,5 KB | 0,066 ms | 0,010 ms | 320 ms / 9 ms / 7,7 MB |
| **`mono` (font)** | **3,9 MB** | **15,2 KB** | 0,117 ms | 0,008 ms | **119 ms** / 22 ms / **11,3 MB** |
| `mono-colors` (font) | 4,2 MB | 15,1 KB | 0,068 ms | 0,006 ms | 152 ms / 99 ms / 29,4 MB |
| `duo` (provider) | 12,3 MB | 49,6 KB | 0,260 ms | 0,010 ms | 208 ms / 25 ms / 35,6 MB |
| `duo-colors` (provider) | 11,6 MB | 50,9 KB | 0,232 ms | 0,024 ms | 291 ms / 35 ms / 43,8 MB |
| `iconimage` (vecchio SVG) | 11,3 MB | 41,7 KB | 0,062 ms | 0,066 ms | 100 ms / 93 ms / 33,1 MB |

Provider: **122 µs** per icona 32 px (ricolorazione 11,7 µs).

Osservazioni:

- Un'icona a un colore costa **15 KB invece di 76 KB** della prima versione. È il doppio di un `Text` con emoji
  (7,5 KB): la differenza è il costo del componente `FluxIcon` (proprietà e binding propri), non del glifo. Il costo
  fisso è il più basso di tutti (3,9 MB).
- **Molti colori diversi hanno un costo a blocco**: con 500 icone in ~360 colori diversi (`mono-colors`) la memoria
  sale di ~18 MB e il frame passa a 99 ms, mentre il costo per icona aggiuntiva resta lo stesso. Nell'app i colori
  sono i pochi token del tema, quindi non incide; per la futura personalizzazione conviene far scegliere tra i
  colori del tema e non colori liberi.
- Le icone a due colori costano ~50 KB l'una: da usare in modo mirato, come previsto.

## 8. Librerie JavaScript portate in C++

Misure dalla stessa cartella, 1 riscaldamento + 5 esecuzioni, mediana. "Prima" = `4073140` (librerie in JS).

| Cosa | Prima (JS) | Dopo (C++) | Esito |
|---|---:|---:|---|
| Catalogo icone, 16 lookup `glyph()` | 12,9 µs | 15,6 µs | ≈ uguale (~0,2 µs per chiamata, irrilevante) |
| Griglia 500 icone: creazione / frame / memoria | 125 ms / 29 ms / 11,3 MB | 123 ms / 20 ms / 11,3 MB | uguale |
| Finestra principale: creazione / memoria | 3.311 ms / 121,9 MB | 3.091 ms / 121,1 MB | uguale (entro il rumore) |
| **Filtro + albero file, commit di 2000 file** | **9,4 ms** | **18,9 ms** | **2× più lento → non adottato** |

Filtro e albero dei file restano in `FluxUiUtils.js`. L'algoritmo in C++ puro (senza QML) impiega 11,2 ms, quanto
il JS compilato dal JIT di V4; il resto è la conversione di migliaia di mappe tra JS e `QVariant` all'andata e al
ritorno (solo il filtro: 0,95 ms in JS contro 6,4 ms passando dal C++). Per guadagnare davvero servirebbe un modello
C++ (`QAbstractListModel`) alimentato direttamente dal ViewModel, senza passare dagli array JS.

**Compilazione AOT dei QML** (`qmlcachegen --verbose`, 117 file): 4.190 binding e funzioni compilati in C++ su
~9.750 (~43%). Solo 270 fallimenti sono "funzioni senza annotazioni di tipo", per lo più gestori di segnali i cui
parametri Qt 6.6 non permette di annotare. Una prova su `CommitGraphRowDelegate` lascia invariato il numero di
funzioni compilate (80 → 80), perché il compilatore si ferma subito dopo su tipi che non risolve (`[unresolved-type]`:
6.124 avvisi, oggetti per id, dati `var`). Le annotazioni da sole non portano benefici: la leva è far risolvere i
tipi del modulo QML a `qmlcachegen`.

## 9. Come rieseguire

```bash
# Build: target gf_bench_ui_icons (GF_BUILD_BENCHMARKS=ON, GF_BUILD_DESKTOP=ON)
gf_bench_ui_icons <scenario> [count] [qmlRoot]
# es.
gf_bench_ui_icons mono 500
gf_bench_ui_icons app 1 path/to/src/desktop/ui/qml
```

Ogni esecuzione stampa una riga JSON (`createMs`, `frameMs`, `privateKiB`, `deltaPrivateKiB`, ...). Su Windows servono
`QML_IMPORT_PATH` e `QT_PLUGIN_PATH` della installazione Qt se le DLL non sono state distribuite con `windeployqt`.
