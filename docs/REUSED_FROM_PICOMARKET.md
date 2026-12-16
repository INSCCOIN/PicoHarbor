# What PicoHarbor reuses from PicoMarket

PicoHarbor is built on the platform layer, project structure and UI
conventions of [PicoMarket](https://github.com/INSCCOIN/PicoMarket/tree/Release-Test)
(Release-Test branch). This list was checked with `cmp`/`diff` against that
branch.

## Copied unchanged

| File | What it is |
|---|---|
| `platform/picocalc/sd_spi.c`, `sd_spi.h` | SD card over SPI0 (from CalcIDE) |
| `platform/picocalc/diskio.c` | FatFs disk glue |
| `third_party/fatfs/*` | FatFs R0.16 with upstream patches |
| `src/gfx.h` | 4-bit framebuffer and text-grid API |
| `src/font6x12.h`, `font_tamzen.h`, `font_gohu.h`, `font_crisp.h` | the four 6x12 fonts |
| `pico_sdk_import.cmake` | Pico SDK locator |
| `tools/bdf2c.py` | font converter |
| `FONT_LICENSE`, `LICENSE` | licences |

## Copied with trivial edits (names and comments)

| File | Change |
|---|---|
| `src/gfx.c` | one comment line |
| `src/platform.h` | "PicoMarket" → "PicoHarbor" in comments |
| `src/rng.c` | one comment line (same xorshift generator, seeded from `G.rng`) |
| `platform/picocalc/heap_check.ld` | the error message names PicoHarbor |
| `platform/picocalc/main.c` | LCD (ST7365P on SPI1), I2C keyboard, PWM sound, battery, dynamic CPU clock with core-voltage and flash-divider handling, SD mount, crash report and hardware check are PicoMarket's. Changed: the folder is `PicoHarbor` (and `PicoHarbor/Challenges`), the diagnostic build is `PICOHARBOR_DIAG`, the hardware check builds a PicoHarbor test world, build tag. |
| `CMakeLists.txt` | target names `picoharbor` and `picoharbor_diag`; otherwise identical (same libraries, printf, stack size, heap check) |
| `platform/desktop/Makefile` | binary name |

## Adapted (PicoMarket's structure, new content)

| File | From PicoMarket | New in PicoHarbor |
|---|---|---|
| `src/settings.c`, `settings.h` | themes, accent colours, colour-blind pair, currencies, up/down colour schemes, key=value file format, the settings table style, CPU speed options | port/world settings (ports, operators, harbor, fleet, starting cash ladder), auto-pause on fills, reinvest, feature switches (options, shorting, news, league) |
| `src/ui.c` | screen layout (header, tabs, footer, message line), header fields, battery and CPU indicators, speed ladder, chart drawing (candles, line, volume, hollow candles), global keys, CPU governor, frame loop | port-specific header/tabs, heatmap/analytics keys, F6 goal |
| `src/ui.h` | UI state and screen numbering style | new screens |
| `src/ui_screens.c`, `ui_more.c`, `ui_extra.c`, `ui_trade.c`, `ui_scen.c` | screen conventions (1–0 screens, B/S tickets, T/O/R filter-sort-reverse, X twice to close, `:` command line, saves with confirm, settings list, scenario picker/editor/goal flow) | all screen content is new: lanes, ports, ships, berths, projects, economy, calendar, operators, options chain, heatmap modes, analytics/what-if, shipping commands |
| `src/scenario.c`, `src/custom.c` | the scenario/challenge design: five fixed scenarios, six-digit challenge codes, records.txt, unranked admin, custom `.scn`/`.chal` key=value files, base32 23-character share codes | the scenarios, goals, rules and conditions are PicoHarbor's |
| `src/save.c` | slot layout (autosave + 8), the Saves-screen header | a binary chunked format (PicoMarket's saves are text) |
| `platform/desktop/main.c` | the harness shims (virtual clock, key queue, folder as SD card, PPM screenshots, script runner) | the self-test and script commands are new |
| `tools/shots.txt` | script format | the tour |

## New

`src/game.h`, `internal.h`, `ui_manage.c`, `world.c`, `econ.c`, `fleet.c`, `book.c`,
`sim.c`, `ai.c`, `deriv.c`, `news.c` — the whole shipping simulation:
world generation, economy and calendar, voyages and ports, the order book
and market maker, pricing, AI operators, options and futures, and news.
`examples/Challenges/*`, `tools/shots.sh`, the docs.
