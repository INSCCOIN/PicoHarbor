/* Shared between the simulation files only (not the UI). */
#pragma once
#include "game.h"

extern const float   COM_BASE[NUM_COM];      /* $ per unit at a 20-day haul */
extern const uint8_t COM_SECTOR[NUM_COM];    /* the sector each cargo follows */

float rate_supply(int ai);                   /* nominal fleet capacity on a rate's lane, units/day */
float lane_rate_base(int com, int lane);
float asset_congestion(int ai);
int   event_visible(const Event *e);
void  book_ai_limit(int ai, int side, float px, float qty, int owner);
float lane_policy(int lane);                 /* tariffs and sanctions: demand multiplier */
uint32_t vessel_cap(int type, int size);
