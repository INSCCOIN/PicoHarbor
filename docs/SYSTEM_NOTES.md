# PicoHarbor system notes

How the simulation fits together, and where to change things. All game code
is portable C11 in `src/`; the platform layer (`platform/picocalc/main.c`,
`platform/desktop/main.c`) implements `src/platform.h` and nothing else.

## The state

Everything that is saved lives in one struct, `Game G` (`game.h`), with
fixed-size arrays (no heap). Limits are `#define`s at the top of `game.h`
(`MAX_PORTS 24`, `MAX_OPS 41`, `MAX_VESSELS 200`, `MAX_ASSETS 64`, `HIST 160`
daily bars...). The game state is about 178 KB; the Pico has room for
growth, but check `arm-none-eabi-size` after raising a limit (the link
fails if the heap would drop under 4 KB).

The UI state `U` (`ui.h`) is not saved. Settings `CFG` (`settings.h`) go to
`settings.config`.

Randomness only comes from `rnd_*()` (`rng.c`), seeded from the world seed
and stored in `G.rng`, so a save replays exactly. Never call `rand()` or
use the clock inside the simulation.

## One hour: `sim_tick()` (`sim.c`)

```
econ_hour()      sectors, hype, fuel, storms, chokepoints   (econ.c)
fleet_hour()     voyages: idle -> wait -> load -> sail -> dock   (fleet.c)
for each asset:
  fair = asset_fair(i)   fundamental value + named drivers
  book_mm(i)             market maker re-quotes around the price  (book.c)
  noise_trade(i)         background flow toward fair value
ai_hour()        AI operators trade                          (ai.c)
orders_hour()    player stops, trails, TWAP slices, brackets (book.c)
alerts
at hour 24: day_close()   (sim.c)
```

`day_close()` runs the daily jobs: `econ_day()` (cycle, calendar,
events), `fleet_day()` (ship values, projects, warehouses, spillover),
`ai_day()`, `opt_day()` (expiries), borrow fees and margin interest,
`margin_check()`, packing the day's bar into history, `news_close()`
(explains the day's moves), `scn_day()` (goal check), and on month ends
`ai_month()` (capital flows, blow-ups, entrants).

## Prices

Each instrument (`Asset`) has a **fair value** from fundamentals and a
**traded price** from the book. They are linked only by order flow: noise
traders and AI operators lean toward fair value, so the price follows it
with lag, overshoot and noise.

- **Lane rates** (`K_RATE`): demand on the lane (sector demand x lane
  weight x hype x season x policy) against **smoothed fleet capacity**
  (`sup_s`; ships sailing the lane plus a background charter market),
  raised to an elasticity of 2.2 and clamped to 0.3–4.5x the base rate.
  Detours and congestion remove capacity; fuel adds a cost pass-through.
- **Slots** (`K_SLOT`): berth occupancy and congestion at the port.
- **Fuel**: an inventory model (tight/glut) mean-reverting to a fair price
  moved by producer events; `fuel_fwd(m)` gives the term curve, which the
  `FUEL nM` futures track (`fut_fair`).
- **Indexes**: weighted baskets of the above.

`asset_fair()` also fills `drv[]`, the log contribution of each driver
(`DR_DEMAND`, `DR_CAPACITY`, `DR_FUEL`, `DR_CONGEST`, `DR_DISRUPT`,
`DR_FLOW`, `DR_SEASON`, `DR_POLICY`). At the close `news.c` compares
`drv` with `drv_prev` to say *why* a price moved. A new driver needs a
`DR_*` value and a `DR_NAME` entry.

## The order book (`book.c`)

Each asset has a `Book` of up to 10 bid and 10 ask levels. Quotes carry an
owner (−1 market maker, 0 player, 1..40 AI) and an order id. Taking
liquidity walks the book (`book_exec`); what is left is filled by the
market maker at a worse price with price impact. The market maker's
spread widens with congestion and volatility: that is the slippage the
player feels in a jammed port.

Player order types are in `order_place()`: `OT_MKT`, `OT_LMT`, `OT_STP`,
`OT_TRAIL`, `OT_TWAP`, `OT_BRK` (which spawns `OT_TP` + `OT_SL`, one
cancels the other). Triggers are checked in `orders_hour()`. A new order
type needs: an `OT_*` value and `OT_NAME` entry, a case in `order_place()`
and in `orders_hour()`, and a ticket entry (`TICKET_TYPES` in
`ui_trade.c`).

`on_fill()` is the only place positions, average cost, cash and realised
P&L change for an instrument fill; it plays the fill sound and handles
auto-pause.

## Ships, ports and berths (`fleet.c`)

A `Vessel` cycles `VS_IDLE → VS_WAIT` (queue for a berth) `→ VS_LOAD →
VS_SAIL → ` arrival. Handling time depends on cranes, queue time on
free berths (assigned berths skip the queue), sailing time on the lane and
any detour. Revenue is settled on departure: capacity x load x rate (the
rate locked at loading, else spot) − fuel − running costs − port dues.
Load depends on lane utilisation and the operator's reliability.

Ports track congestion (queue vs berths and handling), occupancy,
reputation, strikes and storms. Berth owners earn the dues of every call.
`berth_price_k()` prices berths off a 20-day average of the port's slot
market, damped, so harbour values don't swing with one busy week.

Ship management (v1.1): `Vessel.speed` (`SP_*`, 0 = normal so old saves
are unchanged) scales sailing time, fuel and wear (`SP_TIME`, `SP_FUEL`,
`SP_WEAR` at the top of `fleet.c`). `refits` holds fitted `RF_*` bits;
`pending` holds refits and `RF_MAINT` booked for the next dry dock, which
starts at departure (or at once if the ship is idle, queued or laid up) as
state `VS_DOCK`. Worn ships (condition under 0.55) can break down at sea in
`fleet_hour()`. `leg_estimate()` is the single estimate of a leg's net,
used by the Routes and Fleet screens; `depart()` books the real one with the
same `leg_costs()`. To add a refit: an `RF_*` bit below `RF_MAINT`, a name,
price and yard days (`RF_PCT`, `RF_DAYS`), and its effect.

Berth dues: `Berth.price` is the owner's multiplier (0 = 1.0, see
`berth_mult()`). Dues are charged at it, `free_berth()` scores cheaper
berths higher for other operators' ships, and feeder calls pick berths
weighted by 1/price cubed.

Projects (`Project`, `PJ_*`) are paid up front and finish after
`project_days()`. To add a project: a `PJ_*` value, `PJ_NAME`, cost and
days in `project_cost_k()` / `project_days()`, its effect where projects
complete in `fleet_day()`, and a word in `project_kind()` (`ui_trade.c`).

All player and AI physical actions go through `act_*()` functions with an
`owner` argument, so the AI uses exactly the player's rules.

## Economy and events (`econ.c`)

Six demand sectors follow a shared trade cycle plus their own trend and
AR(1) noise. Commodity demand (`com_demand`) mixes sectors (`COM_SECTOR` in
`internal.h`). Events (`Event`, `EV_*`) are scheduled by `cal_schedule()`
to keep about 90 days of calendar filled; each kind has a lead time (how
far ahead it is visible) and a forecast probability. `event_start()` /
`event_end()` apply and undo effects. To add an event kind: an `EV_*`
value, `EVK_NAME`, scheduling odds and lead in `cal_schedule()`, effects in
`event_start()`/`event_end()`, and text in `event_text()`.

## AI operators (`ai.c`)

`Operator` holds cash, instrument positions, strategy (`ST_HUB`,
`ST_NICHE`, `ST_COST`, `ST_SPEC`, `ST_VERT`, `ST_TRAMP`), skill (signal
quality), risk and focus. `ai_hour()` trades toward a target position from
a noisy read of fair value; `ai_day()` scores lanes and buys, sells,
reroutes or lays up ships, buys berths and invests. Blow-ups are wound down
or acquired, and a new entrant takes the seat (`joined_gen`).
A new strategy needs an `ST_*` value, `STRAT_NAME`/`STRAT_DESC`, and cases
in `ai_day()` and the target-position code.

## Commodities, ports, lanes (`world.c`)

Catalogues at the top of `world.c`: 36 ports (name, code, region, hub,
depth, fee...) and 14 lanes (regions, chokepoint, days, cargo weights per
commodity). `world_new()` picks ports and lanes for the world size, builds
berths, ships and operators, and `make_assets()` lists the instruments
(capped by `MAX_ASSETS`). A new commodity needs a `CM_*` value (before
`NUM_COM`; hype cargoes are those `>= NUM_CORE_COM`), its code/name/unit,
sector mix, lane weights and ship sizes.

## Scenarios (`scenario.c`, `custom.c`)

A `ScnDef` describes a world (seed, cash, sizes), starting conditions
(fuel, congestion, cycle, hype, a closed chokepoint, harbour, fleet) and a
goal (`GL_*`, target, months, rule bits `R_*`, floor). `scn_build()` makes
the world from it; `scn_day()` checks the goal. Challenges derive a
`ScnDef` from a six-digit code (`scn_def_code`). Share codes pack a
`ScnDef` into 100 bits, base32 (`code_encode`/`code_decode`): adding
fields means bumping the code layout, so keep old codes decoding.

## Saves (`save.c`)

`FIELDS[]` lists every saved part of `G` with a 4-character tag. A save is
a header plus one chunk per field: tag, element size, count, raw bytes. On
load, a chunk copies the smaller of the stored and current element size
and zero-fills the rest; unknown tags are skipped. So:

- **add fields only at the end of a struct**, and give new state a sane
  zero default or repair it in `load_game()`;
- a new top-level field gets a new tag in `FIELDS[]`;
- bump `SAVE_VERSION` when a repair step depends on the version.

## UI

The tabs are `SCR_MARKET` … `SCR_ECON` (keys 1-0); Log, Saves and Help
sit outside the tab row (`L` on News / `F4`, `F9`, `F1`). The management
screens live in `ui_manage.c`, with a small modal pick-list popup used for
buying ships, dry docks and refits, routing and investments.

`ui.c` owns the frame: header, tabs, footer, message line, global keys and
the clock. Each screen is a `scr_*()` draw function and a `key_*()`
handler returning 1 if it used the key; add a screen by adding an `SCR_*`
value, both functions, and cases in `draw()` and the key dispatch in
`ui_frame()`. Drawing is text cells (53 x 26, `gfx_text*`) plus pixels for
charts; `gfx.c` only resends rows that changed.

Commands are parsed in `run_command()` (`ui_trade.c`): tokens are upper
cased, `asset_at()` matches one- or two-word tickers, `num()` accepts
`k`/`m` suffixes. Add a verb there and a line to the help page
(`ui_more.c`).

## Testing

`platform/desktop/picoharbor_host --selftest` runs the engine checks and a
two-year soak; add a `CHECK()` for every new mechanic. `--script` drives
the real UI with keys and commands; `tools/shots.sh` regenerates the
screenshots in `docs/screens/`.
