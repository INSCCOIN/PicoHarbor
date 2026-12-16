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
| `platform/picocalc/main.c` | LCD (ST7365P on SPI1), I2C keyboard, PWM sound, battery, dynamic CPU clock with core-voltage and flash-divider handling, SD mount, crash report and hardware check are PicoMarket's. Changed: the folder is `PicoHarbor`, the diagnostic build is `PICOHARBOR_DIAG`, the hardware check builds a PicoHarbor test world, build tag. |
| `CMakeLists.txt` | target names `picoharbor` and `picoharbor_diag`; otherwise identical (same libraries, printf, stack size, heap check) |
| `platform/desktop/Makefile` | binary name |

## Adapted (PicoMarket's structure, new content)

| File | From PicoMarket | New in PicoHarbor |
|---|---|---|
| `src/settings.c`, `settings.h` | themes, accent colours, colour-blind pair, currencies, up/down colour schemes, key=value file format, the settings table style, CPU speed options | world settings (ports, rival lines, starting berths and ships, starting cash ladder), pause when a ship goes idle, option switches (rate news, rivals league) |
| `src/ui.c` | screen layout (header, tabs, footer, message line), header fields, battery and CPU indicators, speed ladder, line charts, keycap hints, global keys, CPU governor, sound cues, frame loop | the ten management tabs, bankruptcy flag, ship and route numbering |
| `src/ui.h` | UI state and screen numbering style | new screens |
| `src/ui_more.c` | saves screen with confirm, help pages, main menu with logo, new game form, settings list | the help text and menu entries |
| `src/ui_cmd.c` | the `:` command line (history, tokenizer, number parsing) | the shipping commands and the pick list popup |
| `src/save.c` | slot layout (autosave + 8), the Saves-screen header | a binary chunked format (PicoMarket's saves are text) |
| `src/news.c` | the news and log rings | — |
| `platform/desktop/main.c` | the harness shims (virtual clock, key queue, folder as SD card, PPM screenshots, script runner) | the self-test and script commands |
| `tools/shots.txt` | script format | the tour |

## New

`src/game.h`, `internal.h`, `world.c`, `econ.c`, `cargo.c`, `ship.c`,
`company.c`, `sim.c`, `ui_company.c`, `ui_routes.c`, `ui_fleet.c`,
`ui_ports.c` — the whole shipping simulation: world and sea distances,
economy and calendar, cargo between port pairs and freight rates,
contracts, ships, voyages and port calls, dry docks and refits, berths and
port projects, companies, the bank, crew, the AI rival lines, and every
management screen. `tools/shots.sh` and the docs.
