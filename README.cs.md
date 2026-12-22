# stairsLight

[English](README.md) | **Česky**

Řídicí jednotka **LED osvětlení schodiště s 24 schody** postavená na ESPHome.
Když někdo vstoupí na schodiště, schody se rozsvěcují jeden po druhém ve směru
chůze („vlna“), svítí, dokud se na schodech něco děje, a potom postupně zhasínají
ve stejném směru.

Jádrem je **ESP32-C3 Super Mini**, dva 16kanálové PWM obvody **PCA9685**
a 24 výstupů s MOSFETy spínajícími proti zemi, doplněné hardwarovou nadproudovou
ochranou. Plně integrováno do **Home Assistantu** přes nativní API ESPHome.

- Projekt DPS (OSHWLab): <https://oshwlab.com/jdobry/schody_v2>
- Editor EasyEDA Pro: <https://pro.easyeda.com/editor#id=4f914408ed564361a6282fb96deb09a3>
- Schéma (PDF): [`doc/schematic.pdf`](doc/schematic.pdf)

## Vlastnosti

- **Vlna podle směru** – spodní čidlo rozsvěcuje schody směrem nahoru, horní
  směrem dolů. Zhasínání probíhá ve stejném směru jako rozsvícení.
- **Každý schod má vlastní stavový automat** – vlastní časovače náběhu a doběhu,
  takže se vlny z obou konců mohou potkat, a schod, který právě zhasíná, se při
  novém spuštění okamžitě znovu rozsvítí ze své aktuální úrovně.
- **Držení při aktivitě** – časovač zhasnutí se rozběhne až po uvolnění
  posledního PIR, takže lidé stojící na schodech nikdy nezůstanou ve tmě.
- **Stmívání podle vnímaného jasu** – jas se počítá lineárně ve vnímaném
  prostoru a gama korekce (γ = 2,2) se aplikuje až při zápisu do PWM.
- **Rozložení proudu** – každý kanál má ručně nastavenou fázi PWM, takže se LED
  pásky zapínají v různých okamžicích periody a špičkový odběr zůstává nízký.
- **Bez zázněje / moaré** – oba obvody PCA9685 záměrně běží na různých
  frekvencích PWM (≈254 Hz a ≈339 Hz).
- **Nadproudová západka** – čtyři komparátory hlídají bočníky; při přetížení
  klopný obvod hardwarově vypne všechny výstupy PCA až do opětovného odjištění.
- **Noční svícení** – vybrané schody za tmy trvale slabě svítí, ve dvou
  nezávislých skupinách s vlastním jasem. Tma se určuje z polohy slunce, kterou
  si ESP počítá samo, takže funguje i bez Home Assistantu.
- **Stavová LED** – v klidu pomalu „dýchá“, při rozsvíceném schodišti svítí.
- **Webové rozhraní** – vestavěný webserver ESPHome (v3) pro samostatné použití.
- **Vše se nastavuje z Home Assistantu** bez nového nahrávání firmwaru.

## Hardware

| Blok | Součástky | Poznámka |
|---|---|---|
| MCU | ESP32-C3 Super Mini | Wi-Fi, framework ESP-IDF |
| PWM | 2× PCA9685 (I²C `0x40`, `0x41`) | 12 schodů na obvod, kanál 8 obvodu `0x41` = stavová LED |
| Výstupy | 24× N-MOSFET AO3422, nulová dioda SS14, indikační LED na každém kanálu | spínání proti zemi, konektory CN1–CN6 (po 4 schodech) |
| Nadproud | čtyřnásobný komparátor LM2901 + klopný obvod SN74LVC1G74 | 4 skupiny bočníků: schody 1–6, 7–12, 13–17, 18–24 |
| Napájení | vstup 5–24 V, ochrana proti přepólování P-MOSFETem, měnič LMR33630 → 5 V | LED pásky jsou napájené přímo ze vstupního napětí |
| Vstupy | 2 vstupy pro spínač/čidlo (nahoře, dole) s ochranou ESD, 2 vstupy PIR, tlačítko SW1 | |
| Navíc | konektor pro OLED, konektory pro I²C čidla, pomocný konektor s budičem 74LVC125 | současný firmware je nepoužívá |

### Zapojení pinů (ESP32-C3)

| GPIO | Funkce |
|---|---|
| GPIO8 / GPIO9 | I²C SDA / SCL (400 kHz) |
| GPIO2 | `EN` – hodiny nadproudové západky (odjištění výstupů PCA) |
| GPIO10 | snímání `/OE` (stav povolení výstupů PCA) |
| GPIO5 | spodní spínač / čidlo (→ vlna nahoru) |
| GPIO6 | horní spínač / čidlo (→ vlna dolů) |
| GPIO1 | spodní PIR (→ vlna nahoru) |
| GPIO20 | horní PIR (→ vlna dolů) |
| GPIO0 | tlačítko SW1 (→ zhasnutí) |

### Povolení výstupů a nadproudová západka

`EN` (GPIO2) je hodinový vstup U6 (74LVC1G74), jehož výstup `Q#` ovládá `/OE`
obou PCA9685. RC člen po zapnutí a nadproudové komparátory drží `CLR#`, takže
výstupy po startu **nejsou povolené**. Firmware nejprve nastaví všechny kanály na
vypnuto a teprve potom vytvoří na `EN` puls high → low → high (skript `pca_arm`).
Protože má `EN` pull-up a v klidu je v log. 1, samotný reset ESP nikdy nevytvoří
náběžnou hranu a nemůže sám výstupy po nadproudovém vypnutí znovu povolit. Po
odstranění závady použijte v Home Assistantu tlačítko **PCA Re-arm Outputs**.

## Firmware

```
stairsLight.yaml                 hlavní konfigurace ESPHome
include/stair_outputs.yaml       přiřazení schodů 1–24 ke kanálům PCA + fáze PWM
components/pca9685_manual/       vlastní ovladač PCA9685 (ruční fáze pro každý kanál)
secrets.yaml.example             šablona pro secrets.yaml
doc/schematic.pdf                schéma
```

### Ovladač `pca9685_manual`

Firmware používá vlastní ovladač PCA9685 v adresáři
[`components/pca9685_manual/`](components/pca9685_manual), který se načítá jako
[externí komponenta](https://esphome.io/components/external_components/) ESPHome
(`source: components` ve `stairsLight.yaml`). Je **nutný**: standardní komponenta
`pca9685` z ESPHome neumí pro tuto desku správně rozložit fáze PWM.

**Proč ne standardní ovladač?** Jeho vyvažování fází `linear` jen rozdělí celou
periodu 4096 tiků podle počtu použitých kanálů v rozsahu od nejnižšího po
nejvyšší číslo kanálu. Na této desce to má dva problémy:

- kanály s nejvyšší fází začínají tak pozdě, že jejich puls přeteče přes konec
  periody PWM – a takový puls viditelně problikne při každé změně střídy, tedy
  při každém stmívání;
- fáze se řídí číslem kanálu, ne skutečným zapojením, takže mezery a kanál
  stavové LED rozložení pokřiví a fázi nejde nastavit pro jednotlivý kanál.

Ovladač `pca9685_manual` vychází ze standardní komponenty a přidává:

- `phase_balancer: manual` a volbu `phase:` pro každý kanál (musí ji mít každý
  kanál, jinak inicializace skončí chybou), takže fáze lze rozložit při dodržení
  omezení „bez přetečení“ níže,
- vynucení stavu **FULL OFF** na všech kanálech v `setup()` (po resetu samotného
  ESP schody nezůstanou svítit), žádný softwarový reset přes I²C general call
  (resetoval by oba obvody),
- po I²C se zapisují jen změněné kanály (klidná sběrnice během 15ms kroků
  animace),
- invertované kanály startují v logickém stavu VYPNUTO,
- varování, pokud by puls přetekl přes konec periody PWM.

### Omezení návrhu

Podrobně jsou popsaná v komentářích v YAML – při jakékoli změně je mějte na
paměti:

1. **Puls nesmí nikdy přetéct přes konec periody** (`fáze + střída ≤ 4095`).
   PCA9685 viditelně problikne, když se přetékající puls změní. Při jasu
   omezeném na 50 % (gama 2,2 → 891 tiků) je nejvyšší možná fáze 3204 a 12 kanálů
   každého obvodu je rozloženo v rozsahu `0…3204` (rozestup ≈291 tiků). Zvýšení
   limitu jasu vyžaduje přepočítat fáze v `include/stair_outputs.yaml`.
2. **Frekvence PWM obou obvodů se musí lišit o více než ~50 Hz**, jinak je na
   rozhraní obou skupin schodů vidět zázněj mezi jejich nezávislými oscilátory.
   Pozor na kvantování předděličky – počítejte se *skutečnou* frekvencí, ne
   s nastavenou.

### Sestavení a nahrání

1. Zkopírujte repozitář do konfiguračního adresáře ESPHome (nebo ho použijte
   přímo s ESPHome CLI).
2. `cp secrets.yaml.example secrets.yaml` a vyplňte přihlašovací údaje k Wi-Fi
   a polohu (`stairs_latitude`, `stairs_longitude` – jen pro noční svícení).
3. Zkompilujte a nahrajte:

   ```bash
   esphome run stairsLight.yaml
   ```

Název zařízení se nastavuje v sekci `substitutions` na začátku `stairsLight.yaml`.

## Home Assistant

### Konfigurační entity

| Entita | Výchozí | Rozsah |
|---|---|---|
| Active Stair Count | 24 | 1–24 |
| Stair Fade In | 350 ms | 50–5000 ms |
| Stair Fade Out | 600 ms | 50–10000 ms |
| Stair Step Delay (On) | 120 ms | 0–5000 ms |
| Stair Step Delay (Off) | 120 ms | 0–5000 ms |
| Off Delay After Last Trigger | 90 s | 0–300 s |
| Maximum Stair Brightness | 15 % | 2–50 % (vnímaný jas) |
| Night Light Mode | Sun | Off / Sun / Always |
| Night Light A Stairs | `1` | seznam schodů, viz níže |
| Night Light A PWM Duty | 1 % | 0,1–5 % (skutečná střída PWM) |
| Night Light B Stairs | `last` | seznam schodů, viz níže |
| Night Light B PWM Duty | 1 % | 0,1–5 % (skutečná střída PWM) |

### Noční svícení

- **Režim** – `Sun` rozsvítí vybrané schody, když je slunce níž než
  `night_sun_elevation` (v sekci `substitutions`, výchozí 0°), `Always` svítí bez
  ohledu na tmu (hodí se na zkoušku), `Off` funkci vypne.
- **Seznam schodů** – čísla, rozsahy a `last` (poslední aktivní schod), např.
  `1,5-8,last`, nebo hexadecimální bitmapa, např. `0x10001` (bit 0 = 1. schod).
  Prázdný seznam skupinu vypne. Pro schod v obou skupinách platí vyšší jas.
- **Čas** se bere ze SNTP, je tedy potřeba síťový přístup k časovému serveru, ale
  ne Home Assistant.
- Běžnou vlnu to neovlivňuje: každý schod svítí vyšším z obou jasů.

### Ovládání a senzory

- Tlačítka: **Trigger Up**, **Trigger Down**, **Turn All Off**, **PCA Re-arm Outputs**
- Binární senzory: Top/Bottom Switch, Top/Bottom PIR, SW1, PCA Output Enable, Dark
- Senzory: Current Direction, Night Light Stairs Map, Max Brightness PWM Duty, WiFi Signal, Uptime

### Akce API

| Akce | Parametry | Popis |
|---|---|---|
| `trigger_up` | `direction: int` (`1` nahoru, `-1` dolů) | spustí vlnu v zadaném směru |
| `trigger_down` | – | spustí vlnu směrem dolů |
| `turn_all_off` | – | postupně zhasne všechny rozsvícené schody |
| `set_active_stairs` | `count: int` | nastaví počet osazených schodů |

Příklad – rozsvícení schodiště z automatizace:

```yaml
action: esphome.stairslight_trigger_up
data:
  direction: 1
```

## Licence

[MIT](LICENSE)
