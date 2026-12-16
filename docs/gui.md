# ALL Studio

ALL Studio è l'interfaccia desktop della toolchain ALL. È realizzata in Python 3 con Tkinter e richiama i tre eseguibili C della distribuzione: `all-tool`, `all-ld` e `all-loader`.

## Requisiti

- Linux x86-64
- Python 3
- Tkinter per la versione di Python installata
- Toolchain ALL compilata localmente oppure installata nel `PATH`

Su Fedora:

```sh
sudo dnf install python3 python3-tkinter
```

## Avvio dal sorgente

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./all-studio
```

Per installare i programmi e l'entry desktop:

```sh
sudo cmake --install build
```

Dopo l'installazione, `all-studio` è disponibile nel `PATH` e ALL Studio compare nel menu applicazioni dell'ambiente desktop, se questo indicizza le applicazioni installate.

## Flusso di lavoro

1. Aprire un sorgente `.asm` dal pannello Esplora progetto o tramite **File → Apri**.
2. Modificare il sorgente. L'editor evidenzia direttive, istruzioni, registri, label, numeri e commenti.
3. Premere **Assembla** (oppure F7). Il file oggetto viene creato sotto `artifacts/`.
4. Premere **Collega** e selezionare uno o più file `.o`. Specificare il simbolo d'ingresso e il percorso dell'eseguibile.
5. Premere **Esegui** (oppure F5) per avviare l'eseguibile selezionato con `all-loader`.
6. Consultare il pannello Output per stdout, diagnostica e codice di uscita.

Il pulsante **Compila** esegue la configurazione CMake e compila i tre programmi. È utile quando si lavora da un archivio sorgente appena estratto.

## Scorciatoie

| Tasto | Azione |
|---|---|
| `Ctrl+N` | Nuovo sorgente |
| `Ctrl+O` | Apri sorgente |
| `Ctrl+S` | Salva |
| `Ctrl+/` | Commenta o decommenta le righe selezionate |
| `F7` | Assembla il sorgente corrente |
| `F5` | Esegue l'ultimo eseguibile collegato |
| `Tab` | Inserisce quattro spazi |

## Posizione degli artefatti

Quando la cartella del progetto è scrivibile, gli oggetti e gli eseguibili creati dalla GUI vengono salvati in `artifacts/` nella radice del progetto. In un'installazione di sistema non scrivibile, vengono salvati sotto `${XDG_DATA_HOME:-~/.local/share}/all-studio/artifacts/`.

## Limiti

ALL Studio è un frontend leggero per i comandi CLI, non un debugger e non implementa un linguaggio Assembly diverso. Le istruzioni, le direttive, i formati ELF e le relocation supportati sono quelli dichiarati nel README principale. Il loader esegue codice nativo con i privilegi del processo corrente: avviare soltanto programmi fidati.
