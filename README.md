# PicoHarbor

A real-time shipping line management game for the
[ClockworkPi PicoCalc](https://www.clockworkpi.com/picocalc), written in C
for the Raspberry Pi **Pico 2 / Pico 2 W** (RP2350).

You run a shipping line against 3 to 15 AI rival lines. Cargo piles up
between port pairs every day. You design **routes** (loops of 2-6 port
calls), put **ships** on them, and they carry the cargo waiting for the
stops ahead: you are paid on delivery. You order ships at the **yard** or
buy them second-hand, set their speed, dry dock and refit them, take
**contracts**, own **berths** and invest in ports, borrow from the
**bank** and set crew wages. It is a sandbox: no goals, no time limit;
grow the line, or go bankrupt.

There is no stock market. Freight rates come from cargo against ships:
crowd a port pair and its rate falls for everyone on it, find one nobody
serves and it pays well. The economy, fuel prices, storms, strikes, canal
closures, tariffs and sanctions move them too.

PicoHarbor reuses PicoMarket's platform code, layout and controls (see
[docs/REUSED_FROM_PICOMARKET.md](docs/REUSED_FROM_PICOMARKET.md)).

| | | |
|---|---|---|
| ![company](docs/screens/01_company.png) | ![routes](docs/screens/02_routes.png) | ![route editor](docs/screens/03_route_editor.png) |
| ![add a port call](docs/screens/04_add_port.png) | ![fleet](docs/screens/05_fleet.png) | ![ship](docs/screens/06_ship.png) |
| ![refit](docs/screens/07_refit.png) | ![shipyard](docs/screens/08_yard.png) | ![second-hand](docs/screens/09_secondhand.png) |
| ![contracts](docs/screens/10_contracts.png) | ![ports](docs/screens/11_ports.png) | ![port](docs/screens/12_port.png) |
| ![map](docs/screens/13_map.png) | ![rivals](docs/screens/14_rivals.png) | ![bank](docs/screens/15_bank.png) |
| ![news](docs/screens/16_news.png) | ![economy](docs/screens/17_economy.png) | ![saves](docs/screens/18_saves.png) |
| ![help](docs/screens/19_help.png) | ![getting started](docs/screens/20_help2.png) | ![command line](docs/screens/21_command.png) |
| ![green phosphor](docs/screens/22_theme_green.png) | ![settings](docs/screens/23_settings.png) | ![menu](docs/screens/00_menu.png) |

The screenshots are made by the desktop harness from the real game code
(`tools/shots.sh`).

## Features

### Routes
- A route is a loop of **2 to 6 port calls**, sailed in order and back to
  the start. Several ships can share a route; up to 48 routes in a world.
- The **route editor** shows each leg (distance, days, the canal on the
  way), an **estimate** of what a ship would earn per loop and per day at
  today's cargo and rates (choose the example ship with H and Z), and the
  most valuable cargo waiting along the loop.
- At each call a ship **unloads** cargo for that port (paid on delivery),
  pays **dues**, then **loads** contract cargo first and then the best-paying
  spot cargo waiting for later stops, up to its free space.
- Each route keeps its revenue, costs, load factor and number of calls, this
  month and last.

### Cargo and freight rates
- 5 cargoes: containers (TEU), dry bulk (t), liquid bulk (t), reefer (FEU),
  project cargo (freight tons). Each port ships out and takes in its own mix.
- Every day each port pair generates cargo from the two ports' trade, how
  much their regions trade, demand in five economic sectors (consumer,
  industry, energy, agriculture, construction), the season, and tariffs and
  sanctions. Cargo nobody picks up drifts to other carriers.
- **Spot rate** = base rate x distance^0.85 x pressure x fuel. Pressure is
  cargo against the capacity all lines put on that pair (0.5x to 2.2x).

### Contracts
- **Volume contracts**: a fixed number of units every week at a fixed rate
  for 3-12 months. Fall more than two weeks behind and the shipper books it
  elsewhere and bills you the penalty.
- **Shipments**: one parcel by a deadline; units short at the deadline pay
  the penalty.
- The board refreshes every few days; you can hold 8. Offers your routes
  already cover at both ends are marked.

### Ships
- 6 hulls (container, bulk carrier, tanker, reefer, multi-purpose,
  heavy-lift), each with its own **cargo mix**; 4 sizes (feeder to mega);
  3 engines (standard, eco: -15% fuel, fast: +8% speed).
- **Speed**: slow, eco, normal, fast. Fuel burn goes with the cube of speed.
- **Wear and breakdowns**: condition falls at sea (faster at high speed);
  under 55% ships break down (days lost and a repair bill).
- **Dry dock** restores condition; book it now or let **auto dry dock** do it
  below a threshold. **Refits** fitted at the next dry dock: scrubber
  (cheaper fuel), hull coating (less fuel and wear), cargo gear (faster in
  port).
- **Shipyard**: design a newbuild (hull, size, engine, refits, delivery
  port), pay 30% now and the rest on delivery 5-11 months later.
  A **second-hand** list of 6-8 ships changes every week.
- Lay ships up (20% crew, no fuel) or sell them in port.

### Ports
- 36 ports in 8 regions (24 in a world at most), with berths, cranes, depth
  and rail. Ships queue when all berths are busy; congestion builds.
- **Own berths**: your ships use them first at 30% of the dues; set your
  dues (x0.5-x3) and rival ships that call there pay you.
- **Invest**: cranes (faster cargo work), warehouse, dredging (deeper: bigger
  ships call without lightering), rail, a new berth. Projects take 2-10
  months.

### Company, crew and bank
- A monthly **P&L**: revenue, fuel, crew, port dues, upkeep, interest, other.
- **Crew wage policy** for the whole company (lean to premium): morale
  speeds port work and cuts breakdowns; under 30 crews may refuse to sail.
- **Bank**: borrow up to 60% of your ships and berths; the rate rises with
  the loan. 60 days with negative cash and negative net worth is
  bankruptcy.

### Rivals and the world
- 3-15 AI lines, each with a specialty (liner, bulk, tanker, reefer, tramp,
  low-cost), a home hub and a risk appetite. They plan loops, buy and order
  ships, take contracts, slow down when fuel is dear, buy berths, borrow,
  and go bust (a new line takes the place).
- The economy: a trade cycle with sector noise, bunker fuel, interest rates.
- The calendar: storms, strikes, canal closures (Suez, Panama, Hormuz,
  Malacca: ships go the long way round), fuel output decisions, tariffs,
  sanctions, rate decisions, peak season, Lunar New Year. Many are known in
  advance with a probability.
- A world map with your routes and every ship at sea.

### Look and feel (from PicoMarket)
12 themes, accent colours, 4 fonts, bold text, colour-blind palette,
currency symbol, header items, tab bar top or bottom, boxed panels, sound
cues with volume, speed ladder x0.25 to MAX, auto-pause, autosave, quick
save, dynamic CPU clock, battery indicator.

## Controls

| Key | Action |
|---|---|
| `1`-`0` | screens: Company, Routes, Fleet, Yard, Deals, Ports, Map, Rivals, Bank, News |
| Space | pause / run the clock |
| `+` `-` | clock speed |
| `.` | step one hour (paused) |
| F2 / F3 | step a day / a week |
| `:` or Tab | command line |
| F1 / F4 / F5 / F9 | help / your log / quick save / saves |
| Esc | back (to the Company screen) |
| M | main menu (autosaves first if set) |

On the screens: arrows move, Enter opens or confirms; the key line at the
bottom shows the rest. Pick lists (ports, ships, routes, refits,
investments) open over the screen: arrows and Enter, Esc cancels.

### Commands

```
route new SHA SIN RTM        a new loop          route R2 SHA SIN RTM JEA
route del R2                 assign #3 R2        assign #3 none
speed #3 slow|eco|normal|fast                    dock #3
refit #3 scrubber|coating|gear                   layup #3     sell #3
autodock #3 50               order cont|bulk|tank|reef|mpp|heavy mid [eco|fast] [SHA]
take C4                      (a contract on the board)
berth buy RTM | berth sell RTM                   dues RTM 1.2
invest crane|warehouse|dredge|rail|berth RTM
borrow 10m | repay 5m | wage 0-4
step 3d | step 12h | clock 8 | save 2 | load 2 | help
```

### Admin commands

Start a command with a period to use the admin tools (a sandbox toolbox;
nothing marks the save). `.help` pages through them.

```
money   .cash 50m | .cash +10m     .debt 0     .rate 2
ships   .ship cont mega [eco|fast] [SHA]   (ready at once)
        .deliver (all newbuilds, nothing more to pay)
        .fix #3|all    .refit #3|all [scrubber|coating|gear|all]    .age #3 0
world   .fuel 300      .clear (end all events)
        .event strike RTM [days] | storm EU | canal suez|panama|hormuz|malacca
             | tariff AS EU | sanctions ME | peak | opec
        .cargo SHA RTM x5 (more cargo waiting)     .day 400 (run to day 400)
rivals  .bankrupt #2|NAME    .rival add [liner|bulk|tanker|reefer|tramp|lowcost]
        .rival remove #2|NAME
ports   .berth RTM 3 (free berths)    .port RTM cranes|depth|rail|fee|rep N
toggles .god (no running costs)       .reveal (all coming events)
```

Regions: US EU AS ME SA AF IN OC. Rivals by league rank (`#2`) or name.

Ships are numbered as on the Fleet screen (`#3`) or named; routes as on the
Routes screen (`R2`); ports by their code.

## SD card

Everything lives in a `PicoHarbor` folder at the root of the card (FAT32
or exFAT), created on first use.

```
PicoHarbor/
  settings.config     settings, key=value with comments
  autosave.phs        autosave (every 5-50 days, set in Settings)
  save1.phs … save8.phs
```

Saves are binary and compact: a header (so the Saves screen can list them
quickly) followed by tagged chunks, one per field of the game state.
Structures only grow at the end and unknown chunks are skipped, so later
2.x versions keep loading 2.0 saves. Saves from 1.x (the trading game) are
a different game and show as empty.

Without a card the game still plays, but saving is disabled.

## Building for the PicoCalc

Requirements: the [Pico SDK](https://github.com/raspberrypi/pico-sdk)
(2.x), `arm-none-eabi-gcc`, CMake.

```bash
mkdir build && cd build
cmake .. -DPICO_SDK_PATH=/path/to/pico-sdk      # PICO_BOARD defaults to pico2
make -j
```

For a Pico 2 W pass `-DPICO_BOARD=pico2_w`.

The build also copies the firmware to `dist/` with the version in the
name, e.g. `dist/picoharbor-v2.1.0.uf2`. The version lives in the `VERSION`
file (shown on the main menu and the start-up screen): bump it for each
release.

To flash: hold **BOOTSEL** on the Pico 2 while plugging it into USB, then
copy `dist/picoharbor-v2.1.0.uf2` (prebuilt in this repository) onto the
drive that appears.

If something doesn't work, flash `dist/picoharbor_diag-v2.1.0.uf2`: it fills
the screen red then green, runs numbered checks (SD card, heap, a test
world), beeps, and shows the code of each key you press.

Pinout (ClockworkPi's PicoCalc examples, as in PicoMarket):

- display: SPI1, GP10–15 (ST7365P, RGB565, chip-select held per transaction)
- SD card: SPI0, GP16–19
- keyboard: I2C1 at 0x1F, GP6/7
- speakers: PWM on GP26/27

Memory use (Pico SDK 2.1.1, GCC 13): about 178 KB of code and 159 KB of
static RAM (the game state is about 90 KB, the 4-bit framebuffer 50 KB),
which leaves about 350 KB of heap. The build fails if the heap would drop
below 4 KB. A game day takes under a millisecond on a desktop.

## Desktop harness (tests and screenshots)

The same game code builds on Linux and macOS without any graphics library:

```bash
make -C platform/desktop
platform/desktop/picoharbor_host --selftest       # engine tests + a 2-year soak
platform/desktop/picoharbor_host --bench 360      # a year at 24 ports, 15 rivals
tools/shots.sh                                    # regenerate docs/screens/*.png (needs Pillow)
```

The harness stands in for the SD card with a folder, `sdcard/PicoHarbor/`
(`PICOHARBOR_SD=dir` to move it, `PICOHARBOR_NOSD=1` for no card).

The self-test checks world generation at every size, sea distances,
determinism; creating a route and assigning ships by command, port calls,
revenue and costs; speed against fuel price; crowding a pair lowering its
rate; a volume contract being delivered; breakdowns of worn ships, dry
docks with a refit, automatic dry docks; a newbuild order (deposit and
delivery) and a second-hand purchase; buying berths, cheap dues winning
rival calls, a crane project; borrowing, interest, repaying, wages lifting
morale; the save/load round trip and deterministic replay after a load;
and a two-year run with 24 ports and 15 rivals.

Scripts (`--script FILE`) take: `world SEED PORTS RIVALS BERTHS SHIPS`,
`key`, `text`, `cmd`, `days N`, `ticks N`, `screen N`, `shot FILE.ppm`,
`save N`, `load N`, `theme N`, `font N`, `ships`, `print`, `wait MS`.
See `tools/shots.txt`.

## Layout

```
src/                 game: model, simulation, AI rivals, UI (portable C11)
platform/picocalc/   LCD, keyboard, SD card, sound, CPU clock for the PicoCalc
platform/desktop/    headless harness for tests and screenshots
third_party/fatfs/   FatFs R0.16 (via PicoMarket / CalcIDE)
dist/                prebuilt firmware, one file per version
docs/                screenshots, system notes, reuse list
tools/               font converter, screenshot script
```

[docs/SYSTEM_NOTES.md](docs/SYSTEM_NOTES.md) explains how the simulation
fits together and how to extend it (new cargoes, hulls, ports, events,
screens, save fields).

## Credits

The fonts are [Spleen](https://github.com/fcambus/spleen) 6x12 by Frederic
Cambus (BSD-2-Clause), Tamzen 6x12, GohuFont by Hugo Chargois (WTFPL) and
Terminus Font by Dimitar Toshkov Zhekov (SIL OFL 1.1, shown in the game as
"Crisp" because "Terminus Font" is a Reserved Font Name). Full licences are
in `FONT_LICENSE`. The SD card uses FatFs by ChaN, and the LCD and SD
drivers come from CalcIDE via PicoMarket. PicoHarbor is an original game.
