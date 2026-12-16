# PicoHarbor

A real-time port, shipping and freight market simulator for the
[ClockworkPi PicoCalc](https://www.clockworkpi.com/picocalc), written in C
for the Raspberry Pi **Pico 2 / Pico 2 W** (RP2350).

You run a small shipping and port business among 12 to 40 AI operators.
Cargo contracts on each lane, berth slots, bunker fuel and its futures, and
the trade indexes all trade in one shared order book. Rates move with cargo
demand against the ships on each lane: the economic cycle, fuel, storms,
strikes, canal closures, tariffs, port congestion and the AI operators'
own trading and fleet decisions all feed in.

At heart it is a management game. You run **routes** (choose which cargo
lanes to serve and with what ships), a **fleet** (speed, maintenance, dry
docks, refits) and **ports** (your berths, the dues you charge, cranes,
warehouses, dredging and rail). Behind it sits a full freight market you
can also trade (long, short, options, futures) to hedge fuel or bet on
rates.

PicoHarbor reuses PicoMarket's platform code, layout and controls (see
[docs/REUSED_FROM_PICOMARKET.md](docs/REUSED_FROM_PICOMARKET.md)).

| | | |
|---|---|---|
| ![routes](docs/screens/23_routes.png) | ![buy a ship](docs/screens/24_routes_buyship.png) | ![fleet](docs/screens/25_fleet.png) |
| ![dry dock and refits](docs/screens/26_fleet_drydock.png) | ![reroute](docs/screens/27_fleet_route.png) | ![ports](docs/screens/28_ports.png) |
| ![invest](docs/screens/29_ports_invest.png) | | |
| ![menu](docs/screens/00_menu.png) | ![market](docs/screens/01_market.png) | ![asset](docs/screens/02_asset.png) |
| ![portfolio](docs/screens/03_portfolio.png) | ![news](docs/screens/04_news.png) | ![log](docs/screens/05_log.png) |
| ![orders](docs/screens/06_orders.png) | ![operators](docs/screens/07_operators.png) | ![economy](docs/screens/08_economy.png) |
| ![calendar](docs/screens/08b_calendar.png) | ![saves](docs/screens/09_saves.png) | ![help](docs/screens/10_help.png) |
| ![chart](docs/screens/11_chart.png) | ![heatmap](docs/screens/12_heatmap.png) | ![analytics](docs/screens/13_analytics.png) |
| ![options](docs/screens/14_options.png) | ![ticket](docs/screens/15_ticket.png) | ![command line](docs/screens/16_command.png) |
| ![green phosphor](docs/screens/17_theme_green.png) | ![synthwave](docs/screens/18_theme_synthwave.png) | ![goal](docs/screens/19_goal.png) |
| ![scenarios](docs/screens/20_scenarios.png) | ![settings](docs/screens/22_settings.png) | |

The screenshots are made by the desktop harness from the real game code
(`tools/shots.sh`).

## Features

### Management (new in v1.1)

- **Route manager (`4`).** Every cargo lane side by side: spot rate and
  its move, utilisation (cargo against ships), your ships and your rivals',
  and what a mid-size ship of yours would net **per day** there. Sort by
  profit, utilisation, rate move or your ships. `B` opens a buy list for
  that route: feeder, mid, large or mega, used (sails now) or newbuild
  (240 days), each with its price and expected net per day. `Enter` opens
  the lane in detail.
- **Fleet manager (`5`).** One line per ship: route, where it is and
  when it arrives, speed, condition, profit this year. For the selected
  ship it shows refits, breakdowns, late calls, yard spending, and what it
  would net a day at each speed.
  - **Speed** (`←` `→`): slow, eco, normal or fast. Slow steaming takes
    35% longer but burns less than half the fuel; fast is 12% quicker and
    burns 45% more. Cheap fuel favours speed; expensive fuel favours slow.
    Faster ships also wear faster.
  - **Maintenance.** Ships wear as they sail. Below 55% condition they
    can **break down at sea**: two to five days late, a repair bill and a
    hit to your reliability (which fills your ships). `D` books a **dry
    dock** (about 12 days, cost rising with age and wear) that restores
    condition. `A` sets an **automatic dry dock** threshold (off, 35-65%).
  - **Refits** (`U`), fitted during a dry dock: scrubber (fuel -12%), eco
    engine (fuel -15%), hull coating (wear -40%) and cargo gear (25%
    faster port calls).
  - **Routing** (`R`): a list of lanes for that cargo with utilisation,
    sailing days and net a day; the ship repositions after its call.
    `L` lays up or reactivates, `X` twice sells.
- **Port manager (`6`).** Ports where you own berths first, then the
  rest: berths, cranes, congestion, queue, your berths, your **dues
  multiplier** and dues earned this month. `←` `→` set the dues on your
  berths at that port (x0.5 to x2.0): ships and feeder traffic pick cheaper
  berths, so higher dues earn more per call but win fewer calls. `B` buys a
  public berth, `I` invests (cranes, warehouse, dredging, rail, a new
  berth, with cost and build time), `X` twice sells a berth.
- AI operators manage their ships the same way: they slow down when fuel
  is dear or a lane is oversupplied, and dry dock worn ships.

### The world and the market

- **A seeded world.** 8 to 24 ports in eight regions, up to 12 lanes
  between them, 12 to 40 AI operators. The same seed and sizes always give
  the same world, and the simulation is deterministic: a save, reloaded,
  plays out exactly the same.
- **Cargo.** Five core commodities, each with its own kind of ship:
  containers (CNTN, TEU), dry bulk (DRYB), liquid bulk (LIQB), reefer
  (REEF) and project cargo (PROJ), plus three **hype cargoes** (LNG, EV
  batteries, green ammonia) whose demand swings with sentiment. Demand
  comes from six sectors (consumer, industry, energy, agri/food,
  construction, green tech), each with its own cycle and noise.
- **Instruments** (all in one order book with a market maker):
  - lane rates, `CNTN AS-EU` ($ per unit shipped; reversed lanes work too:
    `CNTN EU-AS`)
  - berth slots, `SLOT RTM` (a slot-day at a port; its price follows
    queues and congestion)
  - bunker fuel `FUEL` and futures `FUEL 3M`, `FUEL 6M`, `FUEL 12M` (a real
    term curve: contango in a glut, backwardation when tight)
  - container rate futures (`CNTN ... 3M`)
  - indexes: `HTVI` (harbor trade volume), `CNTX`, `BULKX`, `HYPX`, and
    `VSLX` (second-hand ship values)
  - options on the key instruments, priced from their volatility with a
    skew (9 strikes, 3 monthly expiries, lots of 10 units)
- **Orders:** market, limit (day or GTC), stop, trailing stop, TWAP (split
  over N hours) and bracket (entry with take-profit and stop-loss, one
  cancels the other). Fills come from the book, so big orders walk it, and
  **congestion widens spreads** (slippage). Fee 0.1% per trade (min $10).
- **Shorting and margin.** Buying power is 2x net worth. Shorts pay a
  borrow fee (higher on hype cargo); margin debt pays the
  policy rate +2%. Below the margin requirement you get a margin call:
  three days to fix it, then positions are closed for you.
- **Fractional units** everywhere; closing a position (`close`, `cover`,
  `X` twice) always leaves exactly zero.
- **Physical business:**
  - ships (feeder, mid, large, mega) bought second-hand at VSLX prices or
    as newbuilds (months to deliver). Each leg earns capacity x load x the
    spot rate (or the rate locked when loading), less fuel, running costs
    and port dues. Ships age, lose condition and can be laid up.
  - berths: earn port dues on every call. Assign a berth to one of your
    ships (`assign BERTH 3 to VESSEL 14`) so it skips the queue.
  - projects with an **investment lag**: cranes (faster handling),
    warehouses (storage rent, cargo kept through strikes), dredging (bigger
    ships), rail (more cargo), and new berths.
  - **reputation:** on-time operators fill their ships better; ports with
    good records attract more calls.
- **Cascades.** Storms close ports and slow lanes, strikes jam a port and
  spill queues to its neighbours, canal closures (Suez, Panama) and
  Hormuz/Malacca tension send ships on detours that soak up capacity,
  producer cuts spike fuel, tariffs and sanctions cut lane cargo, the
  Lunar New Year lull and the peak season move demand.
- **The economy screen** shows sector demand with 90-day history, hype
  sentiment, the fuel spot history and forward curve, the freight term
  structure (futures vs spot, short-haul vs long-haul), chokepoints,
  tariffs, storms and strikes, and a **calendar** of the next 60-90 days:
  storms are forecast about 10 days ahead with a probability, strikes
  about three weeks, fixtures (Lunar New Year, the peak season, rate
  decisions) months ahead; canal accidents come with no notice.
- **AI operators** with six strategies: hub builders, niche specialists,
  cost cutters, speculators, vertical integrators (cargo plus berths) and
  tramp operators. Each has its own skill, risk appetite and focus. They
  trade, buy and sell ships, reroute, buy berths and invest. Operators that
  blow up are wound down, their assets sold or **acquired**, and **new
  entrants** take their seats. Capital flows in to winners and out of
  losers monthly. The league (`7`) sorts both ways by return, net worth,
  ships or the last 30 days.
- **News that explains itself.** Every fair value is built from named
  drivers (demand, capacity, fuel, congestion, disruption, flows, season,
  policy), so the day's biggest moves come with a reason: "CNTN AS-US
  +22.4%: heavy buying", "SLOT SHA -18.8%: berth demand down".
- **Analytics** (`F8`): equity curve, fleet utilisation, beta to HTVI,
  max drawdown, berth share, fees and financing, exposure by commodity and
  by lane, and a **what-if** for a fuel shock and a demand drop.
- **Real-time clock** from x0.25 to x100 and MAX, pause, step 1 hour,
  1 day, 1 week, or `step 3d` / `step 12h`. The clock **auto-pauses** on
  big events (a canal closes, a margin call, a goal reached) and, if you
  like, on order fills.
- **Scenarios and challenges**, as in PicoMarket:
  - five fixed scenarios: **Fuel shock**, **Congestion crisis**, **Small
    harbor growth**, **Beat the operators** and **Bulk winter** (profit
    from shorts as dry bulk slumps);
  - **random challenges** from a six-digit code: the code picks the world,
    starting conditions, the goal (reach a net worth, finish above one,
    beat HTVI, short profits, a league place, physical assets, berth calls),
    a time limit and sometimes a rule (no shorting, options, futures or
    hype cargo, physical only, a net-worth floor);
  - **your own** (up to 64), made in the on-device editor and saved as
    `Challenges/NAME.scn` or `NAME.chal`; each has a 23-character **share
    code** (`UDSCA-AAUBU-AANT5-SBAAA`) a friend can type in;
  - `F6` shows the goal and progress; **S** there saves the current game as
    your own scenario. Results go to `records.txt`; admin commands
    (`admin cash`, `reveal`) make a run unranked.
- **Settings:** four fonts (Spleen, Tamzen, Gohu, Crisp), twelve themes (Midnight,
  Phosphor green, Daylight, Synthwave, Amber terminal, High contrast and
  more) and a colour-blind chart mode, accent and chart colours, up/down colours, header fields,
  sound, CPU speed (including **dynamic**: it boosts while busy and drops
  back when idle), autosave, auto-pause on fills, **reinvest** port and
  ship income, the default world size and starting cash, and switches for
  options, shorting, news and the operators league.

## Controls

| Key | Action |
|---|---|
| `Space` | Pause or resume the clock |
| `+` / `-` | Speed up or slow down (x0.25 … x100, MAX) |
| `.` `F2` `F3` | Step 1 hour (paused), 1 day, 1 week |
| `1`…`9`, `0` | Market, Asset, Portfolio, **Routes**, **Fleet**, **Ports**, News, Orders, Operators, Economy |
| `←` `→` | On Fleet: ship speed. On Ports: your berth dues |
| `D` `U` `R` `L` `A` | On Fleet: dry dock, refit, reroute, lay up, auto dry dock |
| `B` / `I` | On Routes: buy a ship for that route. On Ports: buy a berth / invest |
| `L` | On News: the log and the trade tape (`F4` too) |
| `↑` `↓` `Enter` | Move through lists and open items. `Esc` goes back |
| `B` / `S` | Order ticket to buy or sell (sell = short when flat) |
| `T` `O` `R` | On lists: filter, sort, reverse the sort |
| `V` | On Market: instruments, lanes or ports. On Asset: instrument, ship, port or lane |
| `G` / `O` | On an instrument: full-screen chart / options chain |
| `W` | Add to / remove from the watchlist |
| `X` (twice) | On Portfolio: close a position or sell a ship/berth |
| `:` or `/` or `Tab` | Command line (`help` lists commands; `↑` `↓` recall) |
| `F1` / `F9` | Help / Saves |
| `F5` | Quick save |
| `F6` | Scenario goal and progress |
| `F7` / `Q` | Heatmap (day change, port congestion, lane utilisation) |
| `F8` | Portfolio analytics and what-if |
| `M` | Main menu |

### Commands

```
buy|bid TK QTY [@ PX] [gtc]      bid CNTN US-EU 500 @ 1800 gtc
sell|ask|offer TK QTY [@ PX]     sell FUEL 200        (no qty: the whole long)
short TK QTY    cover TK    close TK
stop TK QTY @ PX                 sell FUEL trail 5    (trailing stop, 5%)
twap buy TK QTY HOURS            bracket buy TK QTY [@ PX] tp X sl Y
cancel ID | cancel all           alert TK > PX | alert TK < PX
call TK STRIKE LOTS [1-3]        put TK STRIKE -LOTS  (negative lots write)
buy vessel CNTN AS-EU [feeder|mid|large|mega] [new]
sell vessel 14    route VESSEL 14 AS-US    layup 14
buy berth RTM     sell berth 3   assign BERTH 3 to VESSEL 14
invest crane|warehouse|dredge|rail|berth RTM
speed VESSEL 14 slow|eco|normal|fast     dues RTM 1.2   (your berths there)
drydock VESSEL 14    refit VESSEL 14 scrubber|engine|coating|gear
autodock VESSEL 14 50   (0 = off)
goto TK|PORT|LANE|V14    chart TK    chain TK    heat    watch TK
speed 8 | speed max    step 3d | step 12h | step 1w    pause    run
goal    save 2    load 2    help
admin cash N    admin fuel PX    reveal     (unranked)
```

Quantities and prices take `k` and `m` suffixes (`1.5k`). Tickers are
case-insensitive and two-word tickers need no quotes.

## SD card

Everything lives in a `PicoHarbor` folder at the root of the card (FAT32
or exFAT), created on first use.

```
PicoHarbor/
  settings.config     settings, key=value with comments
  records.txt         scenario and challenge results
  Challenges/         your own scenarios (NAME.scn) and challenges (NAME.chal)
  autosave.phs        autosave (every 5-50 days, set in Settings)
  save1.phs … save8.phs
```

Saves are binary and compact: a header (so the Saves screen can list them
quickly) followed by tagged chunks, one per field of the game state. Price
history is stored as packed 16-bit log prices. Structures only grow at the
end and unknown chunks are skipped, so **saves from older versions still
load**. Scenario files are plain text; see `examples/Challenges/` — copy
them to `PicoHarbor/Challenges/` on the card.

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
name, e.g. `dist/picoharbor-v1.1.0.uf2`. The version lives in the `VERSION`
file (shown on the main menu and the start-up screen): bump it for each
release.

To flash: hold **BOOTSEL** on the Pico 2 while plugging it into USB, then
copy `dist/picoharbor-v1.1.0.uf2` (prebuilt in this repository) onto the
drive that appears.

If something doesn't work, flash `dist/picoharbor_diag-v1.1.0.uf2`: it fills the
screen red then green, runs numbered checks (SD card, heap, a test world),
beeps, and shows the code of each key you press.

Pinout (ClockworkPi's PicoCalc examples, as in PicoMarket):

- display: SPI1, GP10–15 (ST7365P, RGB565, chip-select held per transaction)
- SD card: SPI0, GP16–19
- keyboard: I2C1 at 0x1F, GP6/7
- speakers: PWM on GP26/27

Memory use (Pico SDK 2.1.1, GCC 13): about 270 KB of code; about 253 KB of
static RAM (the game state is about 180 KB, the 4-bit framebuffer 50 KB), which
leaves about 255 KB of heap. The build fails if the heap would drop below
4 KB.

## Desktop harness (tests and screenshots)

The same game code builds on Linux and macOS without any graphics library:

```bash
make -C platform/desktop
platform/desktop/picoharbor_host --selftest       # engine tests + a 2-year soak
platform/desktop/picoharbor_host --bench 360      # a year at 24 ports, 40 AI
tools/shots.sh                                    # regenerate docs/screens/*.png (needs Pillow)
```

The harness stands in for the SD card with a folder, `sdcard/PicoHarbor/`
(`PICOHARBOR_SD=dir` to move it, `PICOHARBOR_NOSD=1` for no card).

The self-test checks world generation at every size, determinism, market,
limit, short/cover, trailing and TWAP orders, borrow fees, options, buying
ships and berths, assigning and investing, speed against fuel price,
breakdowns of worn ships, dry docks and refits, automatic dry docks,
berth dues winning or losing calls, the save/load round trip and
deterministic replay after a load, all five scenarios, share-code round
trips, and a two-year run with 24 ports and 40 operators.

## Layout

```
src/                 game: model, simulation, AI operators, UI (portable C11)
platform/picocalc/   LCD, keyboard, SD card, sound, CPU clock for the PicoCalc
platform/desktop/    headless harness for tests and screenshots
third_party/fatfs/   FatFs R0.16 (via PicoMarket / CalcIDE)
examples/Challenges/ example custom scenarios and a challenge
docs/                screenshots, system notes, reuse list
tools/               font converter, screenshot script
```

[docs/SYSTEM_NOTES.md](docs/SYSTEM_NOTES.md) explains how the simulation
fits together and how to extend it (new commodities, ports, events, order
types, screens, save fields).

## Credits

The fonts are [Spleen](https://github.com/fcambus/spleen) 6x12 by Frederic
Cambus (BSD-2-Clause), Tamzen 6x12, GohuFont by Hugo Chargois (WTFPL) and
Terminus Font by Dimitar Toshkov Zhekov (SIL OFL 1.1, shown in the game as
"Crisp" because "Terminus Font" is a Reserved Font Name). Full licences are
in `FONT_LICENSE`. The SD card uses FatFs by ChaN, and the LCD and SD
drivers come from CalcIDE via PicoMarket. PicoHarbor is an original game.
