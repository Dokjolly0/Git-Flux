# Fase 7 — Quanto contesto serve per descrivere un commit

[Proposta di Fase 7](../phase7-ai-assisted-commit-review-workflows.md) · 14 dicembre 2026 · Git 2.53.0 su Linux

> Questa prima misura riguarda la dimensione delle patch. Il [confronto successivo](phase7-evidence.md)
> verifica anche la selezione degli estratti a parità di token e la stabilità dello stile su due cronologie.

## Risultato

**In 68 commit su 100, prendendo i primi 8 KiB della patch si perde almeno un file intero.**
Nello stesso campione, anche l'inventario `--numstat -z` più grande occupa appena 4.352 byte.
Conviene quindi riservare spazio a una panoramica di tutte le modifiche prima di scegliere gli estratti.

Campione locale dei 100 commit più recenti senza merge raggiungibili da `651c83ef470a`.
Per ognuno ho confrontato il commit con il suo genitore, come approssimazione dello staging prima del commit.
Ho misurato i byte prodotti da Git, senza invocare modelli o inviare dati a servizi esterni.

| Output Git | Mediana in byte | Massimo in byte | Totale in byte |
|:--|--:|--:|--:|
| Patch con tre righe di contesto | 26.917 | 460.421 | 5.393.433 |
| Conteggi delle righe aggiunte e rimosse e percorsi (`--numstat -z`) | 331,5 | 4.352 | 52.246 |

| Limite applicato alla patch | Commit oltre il limite | Commit con almeno un file interamente escluso |
|:--|--:|--:|
| 8 KiB | 78 | 68 |
| 16 KiB | 61 | 55 |
| 32 KiB | 47 | 41 |
| 64 KiB | 28 | 22 |

L'ultima colonna conta un commit una sola volta se **almeno un'intestazione** `diff --git` inizia dopo i byte
conservati. Un file tagliato a metà può già compromettere la descrizione senza rientrare nel conteggio.
I byte misurano il volume di input. I token dipendono da modello, codifica e formato del messaggio.
Questi dati non misurano qualità delle risposte, tempi di inferenza o RAM.

## Controprova sul watcher

Il commit `f5d38fa`, esaminato separatamente, introduce il watcher in 14 file. La patch occupa 54.228 byte,
l'inventario 741. Dopo `CMakeLists.txt` e la documentazione, il primo sorgente inizia al byte 7.311,
`fs_event_debouncer.cpp` al 13.144 e i test di integrazione al 37.351, contando da zero.
Un riassunto del solo inizio potrebbe basarsi sulla documentazione senza aver visto la logica o i test.

Per una prova del motore, ricostruire il cambiamento dal genitore. Verificare che gli estratti includano
la condizione `quietElapsed || maxWindowElapsed` e che il riepilogo distingua introduzione del watcher e
ottimizzazione di uno già esistente. Tenere titolo e corpo originali fuori dall'input e confrontarli solo
dopo aver generato la proposta.

## Stile osservato

Tutti i 100 titoli del campione hanno un prefisso del tipo `tipo: testo` o `tipo(scope): testo`. In 95
compare lo scope, in 12 lo scope contiene una virgola. In 97 commit è presente un corpo. La mediana dei
titoli è di 74 caratteri e solo 46 rientrano in 72. Il controllo è sintattico e non certifica l'intera
specifica Conventional Commits. Queste frequenze suggeriscono un formato iniziale per GitFlux. Le
preferenze esplicite dell'utente hanno la precedenza e altri repository richiedono un profilo proprio.

## Riproduzione

Eseguire con Python 3 dalla radice di un clone completo. Lo script legge esclusivamente la cronologia
indicata e stampa dati aggregati. Per le misure conviene usare la stessa versione di Git, senza
personalizzazioni locali del diff. Versioni diverse, attributi e abbreviazioni degli identificatori
possono cambiare i conteggi in byte.

```python
import re
import statistics
import subprocess

base = "651c83ef470a42b23389e5bc32330ef766a47e7c"
watcher = "f5d38fa1e7ff83723884afa7a72a48807508d542"


def git(*args):
    return subprocess.check_output(["git", "--no-pager", "--no-optional-locks", *args])


def diff(commit, *options):
    return git("diff", "--no-color", "--no-ext-diff", "--no-textconv", "--abbrev=7",
               "--find-renames=50%", "--diff-algorithm=myers", *options,
               commit + "^", commit, "--")


def file_offsets(patch):
    return [m.start() for m in re.finditer(rb"^diff --git ", patch, re.MULTILINE)]


commits = git("log", "--no-merges", "-100", "--format=%H", base, "--").decode().splitlines()
assert len(commits) == 100
sizes, inventories, last_file, titles = [], [], [], []
bodies = 0
for commit in commits:
    patch = diff(commit, "-U3")
    sizes.append(len(patch))
    inventories.append(len(diff(commit, "--numstat", "-z")))
    last_file.append(max(file_offsets(patch), default=-1))
    title, body = git("show", "-s", "--format=%s%x00%b", commit, "--").split(b"\0", 1)
    titles.append(title.decode("utf-8"))
    bodies += bool(body.strip())

for values in (sizes, inventories):
    print(statistics.median(values), max(values), sum(values))
for kib in (8, 16, 32, 64):
    limit = kib * 1024
    print(kib, sum(n > limit for n in sizes), sum(n >= limit for n in last_file))

matches = [re.fullmatch(r"[a-z]+(?:\(([^()]+)\))?!?: .+", title) for title in titles]
scopes = [m.group(1) for m in matches if m and m.group(1)]
print(sum(bool(m) for m in matches), len(scopes), sum("," in s for s in scopes), bodies)
print(statistics.median(map(len, titles)), sum(len(t) <= 72 for t in titles))
patch = diff(watcher, "-U3")
print(len(patch), len(diff(watcher, "--numstat", "-z")), file_offsets(patch))
```
