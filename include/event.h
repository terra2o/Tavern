/*
 *
 * event.h for Tavern
 *
 * Copyright 2026 terra2o and contributors
 *
 * Licensed under GPLv3
 *
 */

#ifndef EVENT_H
#define EVENT_H

#include "game_state.h"
#include "sim.h"
#include <stdlib.h>

/* Fight event state */
typedef struct {
    int resolved;
} FightState;

/* Vomit event state */
typedef struct {
    int resolved;
} VomitState;

/* Steal event state */
typedef struct {
    int resolved;
} StealState;

/* Cat trouble event state */
typedef struct {
    int resolved;
} CatTroubleState;

typedef struct {
    int our_kingdom_attack;
    enum Race instigator_race;
    int resolved;
} WarState;

typedef struct {
    int resolved;
} WarSoldiersState;

typedef struct {
    int resolved;
} WarRefugeesState;

typedef struct {
    int resolved;
} WarAttackState;

/* Not an "event" like the others (nothing forces it open, no
   resolution outcome) - just tracks which row is highlighted while
   the player browses/switches suppliers. */
typedef struct {
    int selected; /* index into t->merchants[] currently highlighted */
} SupplierState;

typedef struct {
    FightState fight_state;
    VomitState vomit_state;
    StealState steal_state;
    CatTroubleState cat_trouble_state;
    WarState war_state;
    WarSoldiersState war_soldiers_state;
    WarRefugeesState war_refugees_state;
    WarAttackState war_attack_state;
} EventStates;

void event_fight(World *w, enum Race race);
void event_vomit(World *w, enum Race race);
void event_steal(World *w, enum Race race);
void event_cat_trouble(World *w);
void event_war(Kingdom *k, World *w, enum Race instigator_race);

/* evaluate per-kingdom citizen unrest to trigger wars */
void random_event(World *w);
void random_war_event(Kingdom *k, World *w);

/* check if a visiting citizen triggers a fight, vomit, or steal event */
void event_check_visitor(const Citizen *c, int citizen_idx, const Tavern *b,
                         DayResult *r);

/* dispatch any citizen-triggered tavern events recorded in DayResult */
void evaluate_customer_events(Kingdom *k, Town *t, World *w, int tavern_id,
                              const DayResult *day);

/* Attempt to break up the fight yourself. Returns 1 on success, 0 on failure.
 */
int event_fight_break_up(Tavern *b, World *w);
int handle_steal(int ch, Tavern *b, World *w, enum Race race);

/* War event handlers. Take the player's choice (1/2/3) and apply chance-based
 * outcomes. */
void handle_war_declaration(int choice, Tavern *b, Kingdom *k, World *w);
void handle_war_soldiers(int choice, Tavern *b, const Kingdom *k, World *w);
void handle_war_refugees(int choice, Tavern *b, Town *t, const Kingdom *k,
                         World *w);
void handle_war_attack(int choice, Tavern *b, const Kingdom *k, World *w);

#endif
