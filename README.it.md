# Cossacks Revived

[English](README.md)

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

Una patch non ufficiale per **Cossacks: European Wars** (GSC Game World, 2001) e le sue espansioni **The Art of
War** e **Back to War** su Windows 10/11. Si applica alla propria copia dei giochi: schermo intero alla risoluzione
del monitor, modalità finestra, Alt+Tab che funziona, poco uso della CPU e la traduzione italiana completa delle due
espansioni, mai uscite in italiano.

![I menu delle espansioni in italiano](docs/screenshot.png)

## Giocare

1. Serve la propria copia di Cossacks: European Wars **1.15** (inglese). Provata con l'edizione inglese su CD
   aggiornata alla 1.15 (`dmcr.exe` md5 `dea74f413575793febca00c82b09b154`). Le edizioni Steam e GOG non sono
   ancora provate.
2. Facoltativo, le espansioni: copia la cartella di The Art of War (1.30) in `ArtOfWar\` e quella di Back to War
   (1.35) in `BackToWar\`, tutte e due dentro la cartella di European Wars. Devono essere versioni che partono senza
   il disco (la protezione anticopia dei CD originali non funziona su Windows 10/11).
3. Scarica `Cossacks-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo nella cartella di European
   Wars (quella con `dmcr.exe`), sovrascrivendo i file.
4. Avvia **`Cossacks.exe`**, scegli il gioco e la lingua.

![Launcher](docs/launcher.png)

Ogni gioco tiene il nome del suo exe, `dmcr.exe`: le DLL dell'IA e delle missioni lo cercano.

## Cosa fa

- **Grafica:** il nostro `ddraw.dll` disegna l'immagine a 8 bit del gioco con Direct3D 11 (in alternativa GDI).
  Schermo intero senza bordi o finestra (Alt+Invio), qualsiasi risoluzione fino a quella del monitor (larghezze
  arrotondate a un multiplo di 32, perché il gioco disegna il terreno in colonne da 32 pixel), i menu a 1024x768
  ingranditi con pixel nitidi.
- **Alt+Tab e mouse:** il gioco non blocca più il cursore nel suo schermo e non lo sposta mentre è in secondo piano.
- **CPU:** l'attesa attiva del gioco teneva un core al 100%; ora circa l'8%, con la stessa velocità di gioco.
- **Audio e velocità:** le impostazioni predefinite del gioco avevano i suoni a -40 dB e un ritmo lento; un nuovo
  `mode.dat` ha suoni e musica a 75 e velocità 25.
- **Musica del CD:** le 16 tracce audio del CD suonano da `music\track02.ogg` ... `track17.ogg` (Ogg Vorbis) se le
  metti lì, nella cartella di ogni gioco.
- **Filmati:** `Video\*.avi` (solo sul CD tedesco) vengono riprodotti dentro l'immagine del gioco e si possono
  saltare.
- **Menu multigiocatore senza DirectPlay:** Windows 11 non chiede più di installare la funzionalità DirectPlay.
  `directplay=1` nell'ini la riattiva per le partite in LAN.
- **Traduzioni:** un font modificato non sposta più tutte le immagini del gioco (il controllo del font faceva
  crashare le traduzioni russa e tedesca e rovinava quella ucraina).
- **Italiano per le espansioni:** missioni, briefing, unità, menu e testi di gioco di The Art of War e Back to War
  (circa 4.600 testi), con i termini dell'European Wars italiano ufficiale (FX Interactive) e le sue immagini dei
  menu. Qualche immagine resta in inglese (il pulsante Start, i titoli delle campagne dipinti negli sfondi).
- **Launcher:** `Cossacks.exe` sceglie European Wars o un'espansione e la lingua; "Non chiedere più" ricorda la
  scelta.
- **Niente registro di sistema:** le impostazioni stanno in `CossacksRevived.ini` accanto a ogni gioco.

### Altre lingue per European Wars

European Wars in italiano, tedesco, russo o ucraino viene dai language pack elencati in
[questa guida di Steam](https://steamcommunity.com/sharedfiles/filedetails/?id=1963696111). Non sono nella patch:
`tools/build.py` li trasforma in cartelle `lang\<codice>\` (vedi [Compilare](#compilare)), e il launcher poi le
offre.

## Impostazioni

`CossacksRevived.ini` (il launcher scrive `language`, `game` e `ask`):

| Sezione | Chiave | Significato |
|---|---|---|
| `[game]` | `language` | `en`, `it`, `de`, `ru`, `uk`: i file di una lingua stanno in `lang\<codice>\` |
| `[launcher]` | `ask` | `1` = il launcher chiede a ogni avvio, `0` = avvia l'ultima scelta |
| `[launcher]` | `game` | `ew`, `aow` (`ArtOfWar\`), `btw` (`BackToWar\`) |
| `[display]` | `mode` | `fullscreen` (senza bordi) o `window` |
| `[display]` | `game_resolution` | la risoluzione della prima partita, `LxA` o `auto` (poi si cambia in Opzioni) |
| `[display]` | `max_width`, `max_height` | risoluzione massima offerta, `0` = quella del monitor |
| `[display]` | `filter` | `sharp`, `smooth` o `nearest` |
| `[display]` | `integer_scale` | `1` = solo multipli interi |
| `[display]` | `renderer` | `gpu` (Direct3D 11) o `gdi` |
| `[display]` | `fps` | limite di fotogrammi a schermo intero, `0` = nessuno |
| `[mouse]` | `capture` | `1` = il cursore resta nell'immagine a schermo intero |
| `[audio]` | `music_volume` | volume della musica del CD, percento |
| `[network]` | `directplay` | `1` = DirectPlay per le partite in LAN |
| `[debug]` | `log` | `0` niente, `1` `ddraw_log.txt`, `2` tutto, `3` anche ogni file aperto |

## Problemi noti

- Non ancora provati: le campagne dall'inizio alla fine, salvataggio e caricamento, le partite in LAN.
- Le edizioni Steam e GOG non sono provate: i loro exe possono essere diversi da quelli indicati sopra.

## Compilare

Requisiti: Windows, Visual Studio 2022 (strumenti C++ x86 e CMake), Python 3.12+, 7-Zip, innoextract (per la
musica).

```
build.bat
python tools\build.py [cartella di European Wars] [cartella del gioco]
powershell -ExecutionPolicy Bypass -File tools\make_dist.ps1
```

- `build.bat` compila `ddraw.dll`, `dplayx.dll`, il launcher e lo strumento di test `deskrun.exe`.
- `tools/build.py` crea la cartella del gioco `game\` da un European Wars 1.15 installato (predefinita `Cossacks\`),
  dai language pack in `langpacks\` e dalle espansioni e la musica di un installer nella cartella del repository
  (nomi e md5 in cima allo script; quelli mancanti vengono saltati).
- `tools/it_expansions.py` crea il `lang\it\mods.gs1` delle espansioni da `translations/` (export, check, import,
  glossario).
- `tools/gsc.py` legge e scrive gli archivi GSC.
- `tools/make_dist.ps1` scrive `dist\Cossacks-Revived.zip`.

I dettagli sono in [NOTES.md](NOTES.md) (in inglese).

## Test

- `[debug] log=2` scrive tutto in `ddraw_log.txt`.
- `tools/run_test.ps1` avvia il gioco su un desktop nascosto (senza audio, senza toccare il cursore) con clic
  programmati e screenshot; `tools/sheet.py` affianca gli screenshot.

## Riconoscimenti

- Sean Barrett: stb_vorbis (pubblico dominio / MIT).
- FX Interactive: l'edizione italiana di European Wars, di cui la traduzione delle espansioni riprende termini e
  immagini.
- Gli autori dei language pack e della guida di Steam.

## Licenza

Il codice della patch è sotto [licenza MIT](LICENSE). Cossacks e i suoi dati appartengono ai rispettivi titolari dei
diritti.

## Supporto

Se ti piace questo progetto, puoi sostenermi su [Ko-fi](https://ko-fi.com/xsauroxplayer).
