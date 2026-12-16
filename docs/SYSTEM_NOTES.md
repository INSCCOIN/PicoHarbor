# PicoHarbor system notes

How the game fits together, for anyone changing it. Version 2.0: the
shipping line game (routes, ships, ports). The 1.x freight market is gone.

## State and time

All saved state is one struct, `Game G` (`src/game.h`, about 90 KB): ports,
berths, ships with their cargo lots, routes, contracts, the second-hand
list, port projects, companies, the economy, events, the cargo tables, the
history rings, news and the log. There is no heap use in the game code.

`sim_tick()` (`sim.c`) is one game hour:

- `econ_hour()`: storms fade.
- `ships_hour()`: every ship moves through its states (below), burning fuel.
- every 24th hour, `day_close()`: `econ_day()` (events, sectors, fuel,
  interest rate), `cargo_day()` (cargo generation, capacity on each pair,
  contracts, second-hand list weekly), `ships_day()` (port queues and
  congestion, crew and upkeep, ageing, auto dry docks, finished projects),
  `companies_day()` (interest, morale, emergency credit, bankruptcy, the AI),
  weekly news, the history rings; every 30th day `companies_month()` rolls
  the P&L.

The random generator is xorshift64* on `G.rng` (`rng.c`), so a seed and the
world sizes always give the same game, and a loaded save replays exactly.

## Geography (`world.c`)

36 catalogue ports in 14 sea basins; a world takes the four core hubs (SHA,
RTM, LAX, SIN), then one hub per region, then random ports. Each port has
export and import weights for the five cargoes, berths, cranes, depth
(0-3: the biggest ship size that calls without lightering) and rail.

`port_dist(a, b)` is the basin-to-basin sea distance (a hand table, roughly
real) plus 0.6 x the way from each port to its basin centre; within one
basin, great-circle x 1.25. A chokepoint on the way (`port_choke`) adds a
detour scaled by how closed it is (`G.ec.choke`). Distances are cached per
day.

## Cargo and rates (`cargo.c`)

Daily, for every ordered port pair and cargo:

```
gen  = K[c] * exp[o][c] * imp[d][c] * REG_W[region o][region d] / 10
       * sector demand * season * tariff/sanction factor
       * (3000 / (nm + 2000))^0.3 * strike/storm at the origin * rail * reputation
wait = wait * 0.97 + 0.35 * gen          (what is ready for a ship at o)
```

`offer[o][d][c]` is recomputed daily: each ship on an active route adds
`capacity / loop days / (stops - 1)` to every ordered pair of its stops.

```
pressure  = clamp(sqrt((gen + e) / (0.5 gen + 0.7 offer + e)), 0.5, 2.2)
spot_rate = CG_RATE[c] * (nm / 1000)^0.85 * pressure
            * (0.7 + 0.3 fuel / 600) * (1 + 0.25 choke)
```

Lot revenue is fixed when cargo is loaded (`units x spot rate` then, or the
contract rate) and paid on delivery.

## Ships (`ship.c`)

States: `VS_BUILD` (yard), `VS_IDLE`, `VS_WAIT` (queue for a berth),
`VS_BERTH`, `VS_SAIL`, `VS_DOCK` (dry dock), `VS_LAID`.

- **Port call** (`port_call`, when a berth is free): unload lots for this
  port (or, at 50%, lots for ports no longer on the route); pay dues
  (`fee x size^0.7`, x1.5 when too deep, x0.3 at your own berth, x the
  owner's price at a rival's berth and paid to that owner); load contract
  cargo, then spot cargo for the stops ahead sorted by `rate x capacity`.
  Handling hours = `8 + 30 x moved fraction x size / (cranes / 6)`, x0.7 with
  cargo gear, x1.5 in a storm, +24 h when lightering, x(1.3 - 0.006 morale);
  a strike stops the clock.
- **Capacity**: `ship_cap(hull, size, cargo)`; a ship's lots share one
  space budget (the sum of `units / capacity` stays under 1), so a
  multi-purpose ship can mix cargoes.
- **Sailing**: hours = nm / knots, x(1 + 0.3 storm at the destination).
  Knots = hull knots x engine x speed (slow 0.75, eco 0.87, fast 1.10).
  Fuel t/day = hull fuel x size x speed^3, x0.85 eco engine, x1.25 fast
  engine, x(1.15 - 0.15 condition); 10% of that in port. Scrubbers buy fuel
  at 82%, a hull coating burns 5% less.
- **Wear**: condition falls 0.00005 an hour at sea x speed factor (x0.8 with
  coating). Under 0.55, breakdown chance per hour `(0.55 - cond) x 0.004 x
  (1.5 - morale/100)`: 48-120 h lost, 0.5% of the newbuild price.
- **Dry dock**: 1.5% of newbuild x (1 + 0.05 age) x (1.5 - 0.5 cond), plus
  refits (scrubber 4%, coating 1.5%, gear 3%); 12 days + 5 per refit.
  Booked work starts when the ship next leaves a berth (or at once if idle).
- **Daily costs**: crew (`crew_cost_day`: by size x wage policy; 20% laid
  up), upkeep 0.08 x newbuild $k x (1 + 0.05 age).
- **Value**: newbuild x (1 - 0.04 age) x (0.7 + 0.3 cond) x trade-cycle
  factor; berths are valued at `berth_price_k` (about four years of the
  dues they take).

`route_estimate()` is used by the route editor and by the AI: for each stop,
the cargo that would wait over one loop for the stops ahead, up to the
ship's space, at today's rates, minus fuel, dues, crew and upkeep.

## Companies (`company.c`)

`pay(co, line, usd)` is the one way money moves for income and running
costs; it books to a P&L line. Capital moves (ships, berths, projects,
loans) change cash directly.

- Bank: limit 60% of `fleet_value`; rate = base + 2% + 6% x leverage;
  interest daily. Negative cash borrows automatically up to the limit.
  60 days with negative cash and net worth: bankrupt (the player) or
  replaced by a new line (AI).
- Morale moves 3% a day toward `40 + 15 x wage level` (-5 when unreliable).
- AI, weekly per company: speed by fuel price; delete routes that lost a
  quarter of their revenue last month; place idle ships on the best route
  (own routes discounted by ships already on them, against 40 sampled new
  loops); lay up ships with nothing that pays and sell after half a year;
  take board contracts whose weekly volume is under 40% of the loop's
  capacity; buy second-hand or order newbuilds when cash allows; buy a
  berth at home; repay or borrow.

## Economy and events (`econ.c`)

Five sectors follow a shared trade cycle (one turn in about four years)
with their own phase and AR(1) noise. Fuel is pulled toward a fair price
set by trade, inventories and Hormuz. The calendar keeps about 20 events
scheduled up to 90 days ahead; many are visible in advance with a
probability (0 News, V twice).

## UI (`ui*.c`)

`ui.c`: frame loop, clock, header, tabs, footer, global keys, sound, the
player's ship/route numbering. Screens: `ui_company.c` (1, 8, 9, 0),
`ui_routes.c` (2 and the editor, 7 map), `ui_fleet.c` (3, 4), `ui_ports.c`
(5, 6), `ui_admin.c` (admin commands: a leading `.` on the command line), `ui_more.c` (saves, help, menu, new game, settings), `ui_cmd.c`
(pick list popup, command line). Each screen is a `scr_*` draw function and
a `key_*` handler returning 1 when it used the key.

## Extending

- **A cargo**: add to the `CG_*` enum and the name tables (`world.c`), a
  `CG_RATE`, `CG_SECTOR`, `K_GEN`, a column in each port's export/import
  strings and in `HULL_CAP`. Bump `SAVE_VERSION`: `gen/wait/offer` change
  shape, so old saves of that format need a conversion or a new magic.
- **A hull**: `HT_*`, `HULL_CAP`, `HULL_MAIN`, `HULL_KNOTS`, `HULL_FUEL`,
  `HULL_PRICE`, the names, and the `order` command's keywords.
- **A port**: a line in `PORTS[]` (code, region, basin, hub, lon/lat x10,
  export and import digits).
- **An event**: `EV_*`, its name and lead time, `schedule_one`,
  `event_start`/`event_end`.
- **A screen**: a `SCR_*` value, `scr_*`/`key_*`, the switch in `draw()` and
  `ui_frame()`, a footer hint.
- **A save field**: append it to its struct (never insert) or to `Game`,
  and add a chunk to `FIELDS[]` in `save.c`. Old saves load it as zero.
