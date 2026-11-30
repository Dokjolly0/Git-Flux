# Git Flux — Benchmark icone UI (Windows)

> **Data esecuzione:** 30 novembre 2026
> **Sistema operativo:** Windows 11 Pro (build 26200)
> **CPU:** Intel Core i7-5930K @ 3.50 GHz (6 core / 12 thread) · **RAM:** 32 GB · **GPU:** AMD Radeon HD 5530
> **Build:** Release MSVC, Qt 6.6.2 (MSVC 2019 x64)
> **Strumento:** `gf_bench_ui_icons` (`tests/performance/ui_icon_bench.cpp`)

Obiettivo: misurare il costo delle icone dell'interfaccia (tempo e memoria) dopo il passaggio dalle emoji alle icone
Lucide, e confrontare le alternative di rendering, perché prestazioni e consumo di risorse sono l'obiettivo principale
del progetto.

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

## 2. Risultati — griglia di icone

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

## 3. Risultati — finestra principale

| Albero QML | Creazione | Primo frame | Memoria privata | Working set |
|---|---:|---:|---:|---:|
| Prima (emoji, `04f1b0d`) | 7.955 ms | 284 ms | 125,7 MB | 147,4 MB |
| Ora (Lucide, `FluxIcon`) | **3.155 ms** | 265 ms | **148,5 MB** | **162,8 MB** |

La creazione include anche `AppBootstrap::initialize()`, identico nei due casi.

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
5. **L'avvio è più veloce con le icone Lucide** (3,2 s contro 8,0 s di creazione, mediana di 5 esecuzioni). La causa
   probabile, *non ancora verificata*, è la risoluzione del font di fallback per i glifi emoji (Segoe UI Emoji, font a
   colori) quando il testo con le emoji viene preparato. Con un font a icone caricato esplicitamente questo costo non
   dovrebbe ripresentarsi: da confermare con la misura della finestra principale.
6. Le icone a due colori via provider costano ~130 µs la prima volta per combinazione nome/colori/dimensione, poi sono
   servite dalla cache: adatte a un uso mirato, non come percorso predefinito.

## 5. Raccomandazione

- **Icone a un colore → font a icone di Lucide**, ridotto ai soli glifi usati (subset con `fontTools`): stesso costo
  delle emoji, avvio veloce, colore dal tema tramite `Text.color`.
- **Icone a due colori → provider C++** come oggi, ma con il wrapper leggero (una sola `Image`, nessun elemento
  inutilizzato), usate solo dove serve.
- Obiettivo di verifica: finestra principale **≤ memoria della versione con le emoji** e creazione non peggiore di
  quella attuale.

## 6. Come rieseguire

```bash
# Build: target gf_bench_ui_icons (GF_BUILD_BENCHMARKS=ON, GF_BUILD_DESKTOP=ON)
gf_bench_ui_icons <scenario> [count] [qmlRoot]
# es.
gf_bench_ui_icons mono 500
gf_bench_ui_icons app 1 path/to/src/desktop/ui/qml
```

Ogni esecuzione stampa una riga JSON (`createMs`, `frameMs`, `privateKiB`, `deltaPrivateKiB`, ...). Su Windows servono
`QML_IMPORT_PATH` e `QT_PLUGIN_PATH` della installazione Qt se le DLL non sono state distribuite con `windeployqt`.
