<div align="center">

# ESP32-S3 Handbrake — prova HID Joystick + Brake

> **Variante sperimentale** per Forza Horizon. Questo ramo usa una collezione Generic Desktop (0x01), Joystick (0x04), con l'asse dichiarato nella pagina Simulation Controls (0x02), Brake (0xC5). La variante puramente Automobile Simulation Device non veniva enumerata da DirectInput sul PC di prova. Il ramo `main` resta il joystick Z funzionante. Il report rimane 16 bit, 0–65535; sensore, calibrazione, NVS e console restano invariati. Compatibilità con Forza da verificare sul PC.

**Un magnete, un sensore, un solo asse.**<br>
Firmware per un freno a mano USB con AS5600, calibrazione persistente e console sullo stesso cavo.

![ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3-16213e?style=flat-square)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.1-e7352c?style=flat-square)
![HID](https://img.shields.io/badge/USB_HID-1_asse_Brake-00a88f?style=flat-square)
![AS5600](https://img.shields.io/badge/Sensore-AS5600_I%C2%B2C-3974cb?style=flat-square)

[Collegamenti](#collegamenti) · [Avvio rapido](#avvio-rapido) · [Console](#console-e-comandi) · [Calibrazione](#calibrazione) · [Test](#test)

</div>

## Il progetto

ESP32-S3 Handbrake trasforma la posizione angolare di un magnete in un asse USB
per un freno a mano. Il sensore AS5600 viene interrogato via I²C: la corsa
meccanica viene calibrata e convertita nell'intervallo HID **0–65535**.

Il PC vede un **joystick HID con un solo asse Brake e nessun pulsante**, più una porta
seriale USB CDC per monitoraggio e configurazione. Non serve un driver Windows
personalizzato: il dispositivo è stato verificato con i driver HID e CDC del
sistema. Nei giochi che consentono l'assegnazione degli assi, associare **Brake**
al freno a mano.

```mermaid
flowchart LR
    A["Magnete + AS5600<br/>Angolo assoluto · 12 bit"] -->|"I²C · 100 kHz"| B["ESP32-S3<br/>Calibrazione e conversione"]
    B -->|"USB HID"| C["Freno a mano<br/>1 asse Brake · 16 bit"]
    B <-->|"USB CDC"| D["Console<br/>Monitor e comandi"]
```

### Funzionalità

| | |
| --- | --- |
| **Un solo asse** | Brake assoluto a 16 bit, senza pulsanti o assi aggiuntivi |
| **Sensore senza contatto** | AS5600 a 12 bit, indirizzo I²C `0x36` |
| **Un solo cavo USB** | HID e console CDC esposti contemporaneamente |
| **Calibrazione manuale** | Estremi acquisiti dalla posizione corrente o specificati in gradi |
| **Autocalibrazione** | Rilevamento degli estremi muovendo la barra |
| **Memoria persistente** | Estremi salvati in NVS, conservati dopo lo spegnimento |
| **Manutenzione** | Riavvio temporaneo con USB Serial/JTAG |

I report HID vengono inviati circa ogni **10 ms**; il monitor console viene
aggiornato ogni **100 ms**. I 16 bit sono l'intervallo del report USB: la
risoluzione della misura resta quella a 12 bit del sensore.

## Collegamenti

Servono una scheda ESP32-S3 con **USB nativa accessibile**, un modulo AS5600
compatibile con alimentazione a 3,3 V e un magnete diametrale adatto al sensore.

| ESP32-S3 | AS5600 | Funzione |
| --- | --- | --- |
| **GPIO 8** | SDA | Dati I²C |
| **GPIO 9** | SCL | Clock I²C |
| **GND** | GND | Massa comune |
| **3V3** | Alimentazione 3,3 V del modulo | Alimentazione |

SDA e SCL devono avere pull-up a **3,3 V**; valori tipici sono 4,7 kΩ e spesso
le resistenze sono già presenti sul modulo. Sono abilitate anche le pull-up
interne dell'ESP32-S3. Per il chip AS5600 nudo seguire il circuito di
alimentazione a 3,3 V del datasheet.

La USB nativa usa **GPIO 19 = D−** e **GPIO 20 = D+**. Se la scheda ha anche
una porta con convertitore USB–UART, l'HID va collegato alla porta USB nativa.

## Avvio rapido

### 1. Compila e carica

Prerequisiti: **ESP-IDF 6.1**, Git e un cavo USB dati. Eseguire i comandi da un
terminale con l'ambiente ESP-IDF attivo. Il primo build scarica automaticamente
le dipendenze dichiarate in `main/idf_component.yml`.

```sh
git clone https://github.com/Zer0G/esp32s3-handbrake.git
cd esp32s3-handbrake
git switch experimental/forza-joystick-brake
idf.py set-target esp32s3
idf.py build
idf.py -p PORTA flash
```

Sostituire `PORTA` con la porta effettiva, per esempio `COM41` su Windows o
`/dev/ttyACM0` su Linux. Al termine il dispositivo si riavvia in **HID+console**:
la porta seriale può cambiare numero.

### 2. Apri la console

Nel terminale ESP-IDF, dove Python e pySerial sono disponibili:

```sh
python -m serial.tools.miniterm COM42 115200 --echo --eol LF --dtr 1 --rts 0 --exit-char 24
```

Usare la porta del dispositivo **Handbrake Brake HID + Console**. `COM42` è un
esempio; sostituirla con quella assegnata dal sistema. Il comando funziona
anche da PowerShell con l'ambiente ESP-IDF attivo.

Digitare `help` e premere **Invio**. **Ctrl+X** chiude Miniterm e libera la porta.

### 3. Imposta la corsa

Invia `set min` con la barra nella posizione di riposo, poi `set max` alla
massima escursione. `monitor on` permette di controllare angolo e valore HID.
La calibrazione viene salvata automaticamente. Fino a quando non sono
impostati entrambi gli estremi, l'asse HID resta a zero.

## Console e comandi

La console usa 115200 baud, DTR attivo e terminazione **LF, CR oppure CRLF**.
L'eco è locale al terminale (`--echo` con Miniterm).

| Comando | Descrizione |
| --- | --- |
| `help` | Elenca comandi, sintassi ed esempi |
| `status` | Mostra modalità USB, estremi, calibrazione e stato del sensore |
| `monitor` oppure `monitor on` | Stampa posizione e valore HID ogni 100 ms |
| `monitor off` | Ferma il monitor |
| `set min` | Associa l'angolo attuale al minimo HID, **0**, e salva |
| `set min 170.5` | Associa l'angolo indicato al minimo HID e salva |
| `set max` | Associa l'angolo attuale al massimo HID, **65535**, e salva |
| `set max 220` | Associa l'angolo indicato al massimo HID e salva |
| `cal start` | Avvia una nuova autocalibrazione con estremi temporanei |
| `cal stop` | Ferma l'autocalibrazione e salva gli estremi in NVS |
| `cal cancel` | Annulla l'autocalibrazione e ripristina gli estremi precedenti |
| `cal reset` | Cancella gli estremi salvati e riporta l'asse a zero |
| `reboot jtag` | Riavvia senza HID, con USB Serial/JTAG per una sessione |
| `reboot hid` | Riavvia in HID+console |

Esempio di una lettura durante il monitoraggio:

```text
raw=2114; angolo=185.801 deg; HID=32768; autocal=off
```

Il valore HID dipende dagli estremi calibrati. I comandi sono minuscoli e gli
angoli espliciti devono essere finiti, in **[0, 360)**, con il **punto** come
separatore decimale. Sono arrotondati al passo del sensore, circa 0,088°.

Il parser gestisce Backspace, **Ctrl+C/Ctrl+U** per annullare la riga e ignora
le sequenze ANSI dei tasti freccia/funzione e i delimitatori di incolla. Non
sono implementate cronologia o navigazione del cursore. Le righe oltre
95 caratteri vengono scartate; una nuova connessione CDC azzera i comandi
parziali della sessione precedente.

## Calibrazione

### Manuale

1. Porta la barra a riposo e invia `set min`.
2. Porta la barra alla massima escursione e invia `set max`.
3. Usa `monitor on` per verificare la corsa da 0 a 65535.

È possibile specificare direttamente gli angoli:

```text
set min 170.5
set max 220
```

La calibrazione manuale usa **l'arco più breve tra gli estremi**, fino a 180°,
e gestisce sia il passaggio 360°/0° sia la corsa inversa. Per esempio,
minimo a 220° e massimo a 170° producono un valore HID crescente mentre
l'angolo diminuisce. Per corse oltre 180° usare l'autocalibrazione.

Gli estremi non possono coincidere alla risoluzione del sensore. Senza angolo
esplicito, il comando richiede una lettura corrente valida.

### Automatica

1. Invia `cal start`.
2. Muovi lentamente la barra tra **entrambi gli estremi meccanici**.
3. Invia `cal stop` per terminare e salvare.

Gli estremi vengono aggiornati in RAM durante il movimento e scritti in flash
solo allo stop. `monitor on` può rimanere attivo durante la procedura.
L'angolo minimo osservato corrisponde a HID=0, il massimo a HID=65535; il
passaggio attraverso zero viene seguito in modo continuo.

La corsa deve essere **inferiore a un giro** e di almeno **8 conteggi** del
sensore, circa 0,70°. Un giro completo invalida la sessione: usare `cal cancel`
e ricominciare. Se il sensore perde la comunicazione mentre si muove la barra,
ripetere la calibrazione.

Durante l'autocalibrazione, `set` e `reboot` sono rifiutati: terminarla prima
con `cal stop` oppure annullarla con `cal cancel`.

### Memoria e comportamento fuori corsa

- Fuori dalla corsa calibrata, il valore HID viene limitato a 0 o 65535.
- Calibrazione incompleta, errore I²C, magnete assente o campo fuori intervallo
  portano l'asse a **0** e vengono segnalati dalla console.
- Gli estremi salvati sopravvivono a riavvio, spegnimento e flash che conserva
  la partizione NVS. Monitor e autocalibrazione attiva non vengono persistiti.
- Il driver legge `STATUS` e `RAW ANGLE`: **non programma la memoria OTP**
  dell'AS5600.

## USB, JTAG e aggiornamenti

L'avvio predefinito è **sempre HID+console**. USB-OTG e USB Serial/JTAG
condividono il PHY interno dell'ESP32-S3, quindi il JTAG USB integrato non è
disponibile mentre l'HID è attivo.

Per aggiornare il firmware:

1. Nella console invia `reboot jtag`.
2. Chiudi il terminale seriale.
3. Usa la porta USB Serial/JTAG, che può avere un numero diverso:

```sh
idf.py -p PORTA_JTAG flash
```

La richiesta di manutenzione viene consumata all'avvio: quella sessione espone
Serial/JTAG e gli stessi comandi della console. Il reset successivo, uno
spegnimento/riaccensione o `reboot hid` riportano HID+console. **Nessun eFuse
viene modificato.**

Se la console non risponde, entra nel bootloader ROM tenendo **BOOT** premuto
durante **RESET**, rilascia BOOT e ripeti il flash.

## Risoluzione dei problemi

| Problema | Controllo |
| --- | --- |
| `ESP_ERR_INVALID_RESPONSE` | Alimentazione, massa comune, **SDA=8 / SCL=9** e pull-up |
| Magnete non rilevato o campo fuori intervallo | Tipo, centratura e distanza del magnete; consulta `status` |
| Asse fermo a zero | Controlla sensore e calibrazione con `status` |
| Porta COM occupata durante il flash | Chiudi Miniterm o gli altri monitor seriali |
| Nessuna porta dopo il cambio modalità | Ricontrolla le porte: HID+CDC e Serial/JTAG possono avere numeri diversi |
| Il gioco non rileva il freno | Verifica l'associazione all'**asse Brake** e il supporto HID del gioco |

## Struttura del repository

```text
components/as5600/       Driver I²C riutilizzabile per AS5600
main/
  main.c                Comandi, acquisizione e persistenza NVS
  axis.c                Calibrazione e conversione angolo → asse
  console_line.c        Parser della riga di comando
  usb_device.c          Descrittori e trasporto HID + CDC / Serial-JTAG
tests/
  test_axis.py          Test del codice C di asse e parser sul PC
  probe_hid_windows.py  Verifica HID su Windows, in sola lettura
sdkconfig.defaults      Configurazione riproducibile ESP32-S3
dependencies.lock       Versioni delle dipendenze risolte
```

Il repository include sorgenti e configurazione; `build/`, `sdkconfig`, le
dipendenze scaricate e le impostazioni locali dell'editor non sono versionati.
`dependencies.lock` fissa `esp_tinyusb` **2.0.1~1** e TinyUSB **0.21.0~6**.

## Test

Gli **11 test** compilano ed eseguono il codice C dell'asse e del parser sul PC:
estremi, saturazione, asse inverso, attraversamento dello zero,
autocalibrazione, rifiuto di un giro completo, sequenze di terminale,
righe troppo lunghe, annullamento e riconnessione.

```sh
python tests/test_axis.py
```

Serve un Clang per il computer host. Per indicare un compilatore specifico:

```sh
python tests/test_axis.py /percorso/a/clang
```

Su Windows sono necessari il target x86-64 e `ld.lld.exe` nella stessa cartella
del compilatore; il Clang di Android NDK è adatto. Il compilatore Espressif
dedicato ai microcontrollori potrebbe non includere il target del PC.

Con il dispositivo collegato e avviato in HID, su Windows:

```sh
python tests/probe_hid_windows.py
```

La verifica interroga il dispositivo e controlla la nuova Usage Page e Usage, un asse, zero pulsanti e il report di input. Non modifica la calibrazione. Dopo il flash a gioco chiuso, scollegare e ricollegare il dispositivo. Verificare che Windows esponga il nuovo descriptor; se conserva quello precedente, disinstallare soltanto l'istanza del freno a mano in Gestione dispositivi e ricollegarlo. Avviare Forza con G29 e freno collegati direttamente al PC e provare il binding analogico nel profilo volante personalizzato. Se non funziona, tornare al ramo `main` e riflashare (senza cancellare NVS).

## Riferimenti

- [Datasheet AS5600 — ams OSRAM](https://s3.amazonaws.com/snapeda/datasheet/AS5600_Ams_AG.pdf)
- [ESP-IDF: installazione](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32s3/get-started/index.html)
- [Stack USB Espressif](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_device.html)

Il VID/PID presente nel firmware è destinato allo sviluppo: per distribuire un
prodotto assegnare identificativi USB autorizzati.
