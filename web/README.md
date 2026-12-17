# MBVX — versione web

- `mbvx.html` — MBVX per computer (Chrome/Brave/Edge/Firefox, WebGL2): il visual mixer da cui nasce il plugin.
- `mbvx-iphone.html` — MBVX per iPhone/iPad (Safari): stessa engine, interfaccia a schede per il telefono, modalità
  **Live** a schermo pieno, sorgenti **Microfono** e **Brano** (file audio del telefono), preset 3D del plugin.
- `bridge.js` — collega MBVX a ciò che il browser da solo non raggiunge (Node.js 18+, nessuna dipendenza):
  Art-Net e sACN verso LED wall, barre, fari, strobo e QLC+; OSC; Ableton Link tramite Carabiner.
  Avvio: `node bridge.js` nella cartella di `mbvx.html`, poi apri **http://localhost:17001** (da lì il microfono e
  BlackHole funzionano in qualsiasi browser). Opzioni: `--port`, `--carabiner`, `--bind 0.0.0.0` (uso da un altro
  computer della rete).
- `mbvx-mcp.js` — per Claude Desktop: collega Claude a MBVX passando dal bridge (vedi *Controllo da Claude*).
- `make_iphone.py` — genera `mbvx-iphone.html` da `mbvx.html` e dagli shader in `../Shaders/Presets`:
  `python3 make_iphone.py mbvx.html mbvx-iphone.html ../Shaders/Presets`

## Barra comandi (Ctrl/⌘ K oppure /)

Il pulsante **Comandi**, `Ctrl+K` (Windows) / `⌘K` (Mac) o il tasto `/` aprono una barra dove si scrive cosa fare.
Più comandi si separano con la virgola, con "e" o con "poi". `Invio` esegue, `Tab` completa, `↑` richiama l'ultimo.

| Scrivi | Succede |
|---|---|
| `tunnel` | il preset va sul deck che non si vede e il crossfader ci sfuma sopra |
| `a plasma`, `b frattale julia` | preset su un deck preciso, senza sfumare |
| `deck a velocità 2`, `b param1 30%` | parametri del deck |
| `vai a b`, `taglia a a`, `crossfader 50%` | crossfader (sfumato o di colpo) |
| `palette ambra`, `1-bit`, `bianco e nero` | palette |
| `strobo`, `strobo sul 4`, `strobo off`, `buio`, `inverti`, `specchio` | effetti a pulsante |
| `scia 40%`, `tinta 120`, `zoom 30%`, `caleido 6`, `master 80%`, `fusione somma` | effetti del mix |
| `bpm 128`, `tap`, `auto bpm`, `raddoppia bpm` | tempo |
| `fx eco 60%`, `togli eco`, `fx svuota`, `fx off` | rete effetti |
| `scena 3`, `scena avanti`, `scaletta play`, `cattura scena` | scaletta |
| `aiuto` | elenco dei comandi |

## Rete effetti (pulsante Rete)

Dopo il mix (palette, logo e strobo compresi) l'immagine passa per una catena di nodi, dall'alto in basso, poi va al
proiettore, alla finestra Uscita e alle luci. L'ordine conta: un Eco prima del Glitch ripete l'immagine pulita e la
rompe dopo, al contrario ripete i pezzi rotti. I nodi si spostano trascinandoli o con ▲ ▼.

Nodi: **Eco** (il fotogramma prima resta e si allontana), **Sfocatura**, **Bagliore**, **Separa RGB**, **Glitch**,
**Onda**, **Contorni**, **Poster**, **Schermo CRT**, **Pixel**, **Quattro specchi**, **Gira**. Ognuno ha *Quantità*,
un parametro e *Modula*: il parametro si muove col battito, coi bassi, coi medi, con gli alti o col livello.

Con la rete vuota o esclusa l'uscita va a schermo come prima, senza costi. Ogni nodo acceso è un passaggio in più a
piena risoluzione: sul Mac mini conviene restare su 2-3 nodi o a 720p. La rete si salva nel set.

## Scaletta (pulsante Scaletta)

Prepara un deck come ti piace (preset, parametri, palette, effetti del mix, rete) e premi **Cattura scena**. Ripeti
per le scene successive, poi scegli per ognuna quante battute dura (da 1 a 64) e come si entra: taglio netto oppure
sfumatura di 1 battito, 1, 2 o 4 battute. **Play** le fa scorrere da sole; **Da capo** ricomincia dalla prima.

Un battito prima della fine la scena successiva viene caricata sul deck nascosto, così lo shader ha il tempo di
compilarsi; sulla battuta il crossfader ci passa sopra. Il tempo è quello di MBVX: BPM automatico, tap o Ableton Link
(con Link la scaletta segue le battute di djay Pro o di Live). Vai, Aggiorna, ▲ ▼ e ✕ su ogni scena. La scaletta si
salva nel set.

## Controllo da Claude (MCP)

`bridge.js` fa anche da server MCP: Claude può leggere lo stato di MBVX, caricare preset, cambiare effetti, costruire
una scaletta e scrivere shader nuovi. Il bridge passa ogni richiesta alla pagina aperta e risponde con quello che la
pagina ha fatto (o con l'errore, per esempio la riga dove uno shader non compila: in quel caso il deck resta com'era).

1. Avvia `node bridge.js` e apri **http://localhost:17001**: il controllo remoto si collega da solo. Se apri
   `mbvx.html` da file, premi *Collega Claude* in fondo alla barra comandi.
2. **Claude Code**: `claude mcp add --transport http mbvx http://localhost:17001/mcp`
3. **Claude Desktop**: Impostazioni → Sviluppatore → Modifica configurazione, e nel file
   `claude_desktop_config.json` aggiungi dentro `"mcpServers"`:
   ```json
   "mbvx": { "command": "node", "args": ["/percorso/completo/MBStudio91-Visuals/web/mbvx-mcp.js"] }
   ```
   Se Claude Desktop non trova `node`, metti il percorso completo (sul Mac con Homebrew Intel: `/usr/local/bin/node`;
   `which node` nel Terminale lo dice). Riavvia Claude Desktop con il bridge già acceso.

Strumenti: `mbvx_stato`, `mbvx_elenchi`, `mbvx_comando` (le stesse frasi della barra comandi), `mbvx_preset`,
`mbvx_controllo`, `mbvx_rete`, `mbvx_scaletta`, `mbvx_shader`. Il server accetta solo richieste da questo computer
(controllo dell'intestazione Origin, come chiede la specifica MCP) e parla sia le versioni del protocollo con
`initialize` (2024-11-05 … 2025-11-25) sia la 2026-07-28 senza sessione.

## Lab preset (pulsante Lab)

Crea un preset nuovo da una **foto o un video** di un effetto che ti piace e/o da una **descrizione**.
Il Lab non copia l'immagine: misura simmetria, direzione delle linee, quanti bordi sono dritti, varietà dei colori,
luce al centro, zone morbide (fumo) e, nei video, il movimento; sceglie un modello (blocchi, fili, barre, anelli,
celle, onde) con i colori trovati e scrive uno shader nuovo, reattivo all'audio. Le parole della descrizione
(es. *specchio, raggi, fumo, rosso, diagonale, veloce*) hanno la precedenza sull'analisi.

- **Genera** prova lo shader sul deck; **Varia** ne crea un altro dalla stessa ricetta (seme diverso).
- **Salva nei miei preset**: compare in fondo all'elenco dei deck (gruppo *I miei preset*), salvato nel browser.
  Salva il codice del deck dove l'hai provato, quindi anche i ritocchi fatti nell'editor.
- **Esporta .glsl**: per il plugin, da mettere in `Documenti/MBStudio91 Visuals/Shaders`.
- **Copia richiesta per Claude**: copia una richiesta già pronta (analisi, colori, regole tecniche e shader di
  partenza) da incollare in una chat con Claude per avere uno shader più elaborato; il risultato si incolla
  nell'editor del deck e si salva come sopra.

## Uso su iPhone
1. Carica `mbvx-iphone.html` su un sito **https** (Safari concede il microfono solo alle pagine sicure) e aprilo.
2. *Condividi → Aggiungi alla schermata Home*: si apre come app a schermo intero, lo schermo non si spegne.
3. *Avvia microfono* (o *Brano* per un file audio), poi *Live*. Telefono in orizzontale; verso TV/proiettore con
   adattatore HDMI o AirPlay (duplicazione schermo).

## Uscita luci in MBVX (computer)

Pulsante **Luci** in alto. Gli apparecchi, i canali e le zone funzionano come nel plugin (vedi il README principale);
la patch JSON è la stessa e si passa dall'uno all'altro con *Salva patch… / Importa…*. Uscite:

- **Rete**: Art-Net o sACN tramite `bridge.js` (IP del nodo, 127.0.0.1 per QLC+ sullo stesso Mac, oppure broadcast).
- **DMX USB** direttamente da Chrome/Edge (Web Serial): Enttec DMX USB Pro e compatibili (DMXKing ecc.), oppure
  le interfacce "Open DMX" FTDI (sperimentale). Safari e Firefox non hanno Web Serial.
- **QLC+** Web API: indica gli ID dei widget della Virtual Console per beat, strobo, livello e bassi.
- **OSC** tramite il bridge.

Con **Zone sullo schermo** le zone appaiono sopra l'immagine e si trascinano (angolo in basso a destra per
ridimensionare). **Identifica** fa lampeggiare un apparecchio per trovarlo.

## Mappe MIDI predefinite (tasto MIDI ▾)

Il tasto **MIDI** apre un elenco: in alto le mappe predefinite, in fondo le tue. Quando mappi un controller nuovo con
**Learn** (clic su un comando, poi muovi il controllo), la mappa viene salvata col nome del controller e aggiunta in
fondo all'elenco; il ✕ la elimina. Il MIDI nel browser funziona in Chrome ed Edge (Safari non ha Web MIDI).

| Mappa | Come impostare il controller | Assegnazioni |
|---|---|---|
| Launchkey Mini MK1/MK2/MK3 | MK1/MK2: InControl spento. MK3: pad in Drum (Shift + Drum) | Manopole CC 21-28: Param 1-2 deck A e B, crossfader, scia, zoom, tinta. Pad (canale 10, note 36-51): fila alta preset A, GO A, GO B, preset B, palette, caleidoscopi, fusione, strobo/beat; fila bassa tap, battito 1, strobo (tenuto), buio, inverti, specchio, 0° A e B. Frecce su/giù ×2 e ÷2; tasti tondi (MK1/MK2) GO A/B; Play (MK3) Auto BPM, Record buio |
| Launchkey 61 | Pad in Drum | Manopole CC 21-28: Param deck, scia, zoom, tinta, caleido. Fader CC 41-48 (originale/MK2): velocità, reattività e spin dei deck, transizione, master; fader master CC 7 = crossfader. Pad come il Mini. Sui MK3 i fader in modalità Custom vanno assegnati con Learn |
| Launchpad Mini MK3 | Programmer mode: tieni Session, poi Scene Launch in basso (arancione) | Fila 1 (dal basso): tap, 1, ÷2, ×2, fase ◀ ▶, Auto, buio. Fila 2: strobo, inverti, specchio, palette, caleidoscopi, fusione, strobo/beat. Fila 3: preset A, Tempo/Free A, 0° A … 0° B, Tempo/Free B, preset B. Fila 4: GO A a sinistra, GO B a destra. Tasti in alto e a destra: preset, GO, tap, effetti |
| Launchpad Mini MK1/MK2 | Layout di fabbrica | Stesse funzioni del MK3 (griglia X-Y, tasti tondi in alto CC 104-111) |
| M-Audio Keystation (tutta la serie) | Ottava a 0 | Rotella modulazione CC 1 = crossfader, slider/manopola volume CC 7 = master, pedale CC 64 = strobo. Tasti dal Do centrale (60): Do GO A, Do# inverti, Re GO B, Re# specchio, Mi preset A, Fa preset B, Fa# battito 1, Sol tap, Sol# palette, La buio, La# caleidoscopi, Si strobo |

Fonti dei messaggi MIDI: Novation, *Launchkey Mini* user guide (MIDI Messages Table, Basic mode: pad sempre sul canale 10,
tasti tondi CC 108/109); Novation, *Launchkey MK1 MIDI CC Messages*; Novation, *Launchkey MK3 user guide* (Drum mode,
note C1-D#2 sul canale 10); github.com/cowboy/LaunchkeyMiniMK3 (Play CC 115, Record CC 117, frecce); Novation,
*Launchpad Mini [MK3] Programmer's reference* (Programmer mode, note 11-88) e *Launchpad Programmer's reference*
(layout X-Y, CC 104-111); M-Audio, guide Keystation MK3 (modulazione CC 1, volume CC 7).
