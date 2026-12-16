/* Shared between the simulation files only (not the UI). */
#pragma once
#include "game.h"

extern const float   CG_RATE[NUM_CG];        /* $ per unit per 1000 nm at a balanced market */
extern const uint8_t CG_SECTOR[NUM_CG];      /* the sector that drives each cargo */
extern const float   SZ_SCALE[NUM_SZ];       /* capacity multiplier by size */
int   event_visible(const Event *e);
float pair_policy(int a, int b);             /* tariffs and sanctions between two ports: demand multiplier */
void  ship_unload_all(int si);               /* cargo is lost: pay nothing, drop lots */
void  route_book(int ri, double rev, double cost);

/* admin commands (ui_admin.c) */
extern int admin_reveal, admin_god;
int  admin_event(int kind, int target, int days);
int  admin_clear_events(void);
void ai_replace(int i);
void ai_remove(int i);
void admin_command(const char *line);
