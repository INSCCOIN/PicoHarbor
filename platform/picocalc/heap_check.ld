/* Linked in with the SDK's script: the game's RAM must leave room for the heap.
 * newlib's number formatting (printf %f/%g, strtod) allocates from it, and a
 * failed allocation asserts and crashes, e.g. while reading a save. */
ASSERT(__HeapLimit - end >= 4096, "PicoHarbor: less than 4 KB of heap left - trim static RAM")
