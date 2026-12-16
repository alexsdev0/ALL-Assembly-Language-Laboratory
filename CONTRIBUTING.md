# Contributing

Grazie per l'interesse in ALL.

## Prima di inviare modifiche

1. Mantieni il progetto in C17 e non introdurre dipendenze non necessarie.
2. Aggiungi o aggiorna test per ogni modifica al linguaggio, all'ELF o alla toolchain.
3. Esegui `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`.
4. Esegui `cmake --build build --parallel`.
5. Esegui `ctest --test-dir build --output-on-failure`.
6. Aggiorna README o documentazione quando cambia il formato supportato.

## Ambito

Le modifiche devono rispettare il target Linux x86-64 e non devono descrivere ALL come compatibile con l'intera ISA x86-64 finché le istruzioni e le regole mancanti non sono implementate e testate.

## Stile

Usa nomi espliciti, controlla gli errori delle API di sistema e delle allocazioni, valida le dimensioni prima di leggere o scrivere file ELF e mantieni i messaggi diagnostici comprensibili.
