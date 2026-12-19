/*
 *
 * event.c for "Tavern"
 *
 * Copyright 2026 terra2o and contributors
 *
 * Licensed under GPLv3
 *
 */

#include "event.h"
#include "religion.h"
#include "sim.h"
#include "sim_random.h"
#include <stdio.h>
#include <stdlib.h>

#define FIGHT_MEDICAL_COST 200.0f

#define VISITOR_ROWDY_ANGER 0.6f
#define VISITOR_ORC_FIGHT_ANGER 0.3f
#define VISITOR_VOMIT_ADDICTION 0.5f
#define VISITOR_DESTITUTE_WEALTH 15.0f

#define VISITOR_FIGHT_BASE 0.05f
#define VISITOR_VOMIT_BASE 0.04f
#define VISITOR_STEAL_BASE 0.06f

#define WAR_SPARK_BASE 0.0002f
#define WAR_SUBEVENT_BASE 0.002f

static float race_fight_mult(enum Race race)
{
    switch (race) {
    case ORC:
        return 2.2f;
    case DWARF:
        return 1.3f;
    case ELF:
        return 0.2f;
    case HUMAN:
    default:
        return 1.0f;
    }
}

static float race_vomit_mult(enum Race race)
{
    switch (race) {
    case ORC:
        return 1.5f;
    case DWARF:
        return 0.8f;
    case ELF:
        return 0.4f;
    case HUMAN:
    default:
        return 1.0f;
    }
}

static float race_steal_mult(enum Race race)
{
    switch (race) {
    case ORC:
        return 2.0f;
    case DWARF:
        return 0.5f;
    case ELF:
        return 0.2f;
    case HUMAN:
    default:
        return 1.0f;
    }
}

static float race_war_weight(enum Race race)
{
    switch (race) {
    case ORC:
        return 2.5f;
    case DWARF:
        return 1.1f;
    case ELF:
        return 0.15f;
    case HUMAN:
    default:
        return 1.0f;
    }
}

void event_check_visitor(const Citizen *c, int citizen_idx, const Tavern *b,
                         DayResult *r)
{
    if (r->fight_instigator_idx >= 0 && r->fight_target_idx < 0 &&
        citizen_idx != r->fight_instigator_idx) {
        r->fight_target_idx = citizen_idx;
    }

    if (r->fight_instigator_idx < 0 &&
        (c->anger > VISITOR_ROWDY_ANGER ||
         (c->race == ORC && c->anger > VISITOR_ORC_FIGHT_ANGER))) {
        float chance =
            VISITOR_FIGHT_BASE * race_fight_mult(c->race) * (0.5f + c->anger);
        if (b->religion_id != -1) {
            chance = modifier_get_total(
                MOD_FIGHT_CHANCE, g_religions[b->religion_id].modifiers,
                g_religions[b->religion_id].modifier_count, chance);
        }
        chance = CLAMP(chance, 0.0f, 1.0f);
        if (chance > 0.0f && frand() < chance) {
            r->fight_instigator_idx = citizen_idx;
            r->fight_target_idx = r->last_visitor_idx;
        }
    }

    if (r->vomit_citizen_idx < 0 &&
        (c->anger > VISITOR_ROWDY_ANGER ||
         c->addiction > VISITOR_VOMIT_ADDICTION)) {
        float chance = CLAMP(VISITOR_VOMIT_BASE * race_vomit_mult(c->race),
                             0.0f, 1.0f);
        if (chance > 0.0f && frand() < chance)
            r->vomit_citizen_idx = citizen_idx;
    }

    if (r->thief_citizen_idx < 0 &&
        (c->homeless || c->wealth < VISITOR_DESTITUTE_WEALTH ||
         c->race == ORC)) {
        float chance = CLAMP(VISITOR_STEAL_BASE * race_steal_mult(c->race),
                             0.0f, 1.0f);
        if (chance > 0.0f && frand() < chance)
            r->thief_citizen_idx = citizen_idx;
    }

    r->last_visitor_idx = citizen_idx;
}

void event_fight(World *w, enum Race race)
{
    w->pending_event = EVENT_FIGHT;
    w->pending_event_race = (int)race;
}

void event_vomit(World *w, enum Race race)
{
    w->pending_event = EVENT_VOMIT;
    w->pending_event_race = (int)race;
}

void event_steal(World *w, enum Race race)
{
    w->pending_event = EVENT_STEAL;
    w->pending_event_race = (int)race;
}

void event_cat_trouble(World *w) { w->pending_event = EVENT_CAT_TROUBLE; }

void event_war(Kingdom *k, World *w, enum Race instigator_race)
{
    char buf[160];

    w->pending_event = EVENT_WAR;
    k->at_war = 1;
    k->our_kingdom_attack = rand() % 2;
    k->war_instigator_race = instigator_race;
    k->war_end_day = w->day + 30 + rand() % 61; /* war lasts 30-90 days */

    if (k->our_kingdom_attack) {
        tavern_snprintf(buf, sizeof(buf),
                        "%s citizens in your kingdom started a war!",
                        race_name(instigator_race));
    } else {
        tavern_snprintf(buf, sizeof(buf),
                        "%s forces from another kingdom launched an attack!",
                        race_name(instigator_race));
    }
    log_message(&w->log, buf, LOG_IMPORTANT);
}

void random_war_event(Kingdom *k, World *w)
{
    int town_idx;
    int citizen_idx;

    if (!k->at_war)
        return;

    for (town_idx = 0; town_idx < k->town_count; town_idx++) {
        Town *t = &k->towns[town_idx];
        for (citizen_idx = 0; citizen_idx < t->population.count;
             citizen_idx++) {
            const Citizen *c = &t->population.citizens[citizen_idx];
            if (!c->alive)
                continue;

            if (c->anger > 0.5f || (c->race == ORC && c->anger > 0.2f)) {
                float chance = WAR_SUBEVENT_BASE * race_war_weight(c->race);
                if (frand() < chance) {
                    w->pending_event = (rand() % 2 == 0)
                                           ? EVENT_WAR_SOLDIERS
                                           : EVENT_WAR_ATTACK;
                    return;
                }
            }

            if (c->homeless || c->wealth < VISITOR_DESTITUTE_WEALTH) {
                if (frand() < WAR_SUBEVENT_BASE) {
                    w->pending_event = EVENT_WAR_REFUGEES;
                    return;
                }
            }
        }
    }
}

int event_fight_break_up(Tavern *b, World *w)
{
    const char *race_str = race_name((enum Race)w->pending_event_race);
    char buf[160];
    int win = (rand() % 2 == 0);
    if (b->religion_id == 3) /* Moon religion never loses fights */
        win = 1;

    if (win) {
        b->reputation += 0.30f;
        b->rumor += 0.30f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        b->rumor = CLAMP(b->rumor, 0.0f, 1.0f);
        tavern_snprintf(
            buf, sizeof(buf),
            "You stepped in and broke up the %s brawl. Patrons are impressed.",
            race_str);
        log_message(&w->log, buf, LOG_INFO);
        return 1;
    } else {
        b->money -= FIGHT_MEDICAL_COST;
        tavern_snprintf(buf, sizeof(buf),
                        "You tried to break up the %s brawl but got hurt. "
                        "Medical bill: $200.",
                        race_str);
        log_message(&w->log, buf, LOG_WARN);
        return 0;
    }
}

int handle_steal(int ch, Tavern *b, World *w, enum Race race)
{
    const char *race_str = race_name(race);
    char buf[160];

    switch (ch) {
    case (1):
        if (rand() % 2 == 0) {
            b->reputation += 0.30f;
            b->rumor += 0.30f;
            b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
            b->rumor = CLAMP(b->rumor, 0.0f, 1.0f);
            tavern_snprintf(
                buf, sizeof(buf),
                "You punched the %s thief and they ran away. Folk are impressed",
                race_str);
            log_message(&w->log, buf, LOG_INFO);
            return 1;
        } else {
            b->money -= FIGHT_MEDICAL_COST;
            b->reputation -= 0.30f;
            b->rumor -= 0.30f;
            b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
            b->rumor = CLAMP(b->rumor, 0.0f, 1.0f);
            tavern_snprintf(buf, sizeof(buf),
                            "Turns out, the %s thief is stronger than you! "
                            "You pay for medical expenses, people make fun of you",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
            return 0;
        }
        break;
    case (2):
        b->money -= 50;
        b->reputation -= 0.15f;
        b->rumor -= 0.15f;
        tavern_snprintf(
            buf, sizeof(buf),
            "You called the guards on the %s thief. People think you're a pussy",
            race_str);
        log_message(&w->log, buf, LOG_INFO);
        return 1;
        break;
    case (3):
        b->money -= 100;
        b->drinks[DRINK_ALE].inventory.amount -= 5;
        tavern_snprintf(buf, sizeof(buf),
                        "You ignored the %s thief. People didn't see anything. "
                        "You obviously lost some booze, and money.",
                        race_str);
        log_message(&w->log, buf, LOG_INFO);
        return 1;
        break;
    }
    return 0;
}

void handle_war_declaration(int choice, Tavern *b, Kingdom *k, World *w)
{
    const char *race_str = race_name(k->war_instigator_race);
    const char *race_plural = race_name_plural(k->war_instigator_race);
    char buf[160];

    if (k->our_kingdom_attack) {
        /* Our kingdom is the aggressor */
        switch (choice) {
        case 1: /* back the conquest */
            if (rand() % 2 == 0) {
                b->reputation += 0.20f;
                tavern_snprintf(buf, sizeof(buf),
                                "You cheered on the %s conquest. "
                                "Nationalists love you for it.",
                                race_str);
                log_message(&w->log, buf, LOG_INFO);
            } else {
                b->reputation -= 0.15f;
                tavern_snprintf(buf, sizeof(buf),
                                "You backed the %s war. Several pacifist "
                                "regulars walk out in disgust.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            }
            break;
        case 2: /* side with the defenders */
            if (rand() % 4 == 0) {
                b->reputation += 0.10f;
                tavern_snprintf(buf, sizeof(buf),
                                "You spoke against the %s warmongers. A few "
                                "moralists quietly respect you.",
                                race_str);
                log_message(&w->log, buf, LOG_INFO);
            } else {
                b->reputation -= 0.40f;
                tavern_snprintf(buf, sizeof(buf),
                                "Traitor! You sided against the %s. Locals "
                                "want you out.",
                                race_plural);
                log_message(&w->log, buf, LOG_WARN);
            }
            break;
        case 3: /* stay out of it */
            if (rand() % 2 == 0) {
                b->reputation -= 0.10f;
                tavern_snprintf(buf, sizeof(buf),
                                "You stayed neutral in the %s war. Warmongers "
                                "call you a coward.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            } else {
                b->reputation -= 0.25f;
                tavern_snprintf(buf, sizeof(buf),
                                "Neutrality in a %s war of aggression. Many "
                                "regulars think you lack spine.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            }
            break;
        }
    } else {
        /* Our kingdom is being attacked */
        switch (choice) {
        case 1:                   /* defend the kingdom */
            if (rand() % 3 < 2) { /* 66% */
                b->reputation += 0.30f;
                tavern_snprintf(buf, sizeof(buf),
                                "You rallied against the %s invaders. "
                                "Patriots are proud to drink here.",
                                race_str);
                log_message(&w->log, buf, LOG_INFO);
            } else {
                b->reputation += 0.05f;
                tavern_snprintf(buf, sizeof(buf),
                                "You pledged to resist the %s. Most approve, "
                                "though a few war-weary patrons sigh.",
                                race_plural);
                log_message(&w->log, buf, LOG_INFO);
            }
            break;
        case 2: /* side with the attackers */
            if (rand() % 5 == 0) {
                b->reputation -= 0.20f;
                tavern_snprintf(buf, sizeof(buf),
                                "You sided with the %s invaders. A few "
                                "merchants nod. Everyone else seethes.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            } else {
                b->reputation -= 0.50f;
                tavern_snprintf(buf, sizeof(buf),
                                "%s collaborator! Word spreads like fire. "
                                "Half your regulars swear never to return.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            }
            break;
        case 3: /* stay out of it */
            if (rand() % 2 == 0) {
                b->reputation -= 0.20f;
                tavern_snprintf(buf, sizeof(buf),
                                "You refused to take sides against the %s "
                                "while your kingdom burns. People are "
                                "disgusted.",
                                race_plural);
                log_message(&w->log, buf, LOG_WARN);
            } else {
                b->reputation -= 0.10f;
                tavern_snprintf(buf, sizeof(buf),
                                "You stayed neutral in the %s invasion. Some "
                                "understand, most don't.",
                                race_str);
                log_message(&w->log, buf, LOG_WARN);
            }
            break;
        }
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
}

void handle_war_soldiers(int choice, Tavern *b, const Kingdom *k, World *w)
{
    const char *race_str = race_name(k->war_instigator_race);
    char buf[160];

    switch (choice) {
    case 1: /* give free drinks */
        b->drinks[DRINK_ALE].inventory.amount -= 20;
        b->drinks[DRINK_WINE_APPLE].inventory.amount -= 5;
        b->drinks[DRINK_WINE_GRAPE].inventory.amount -= 5;
        b->reputation += 0.20f;
        tavern_snprintf(buf, sizeof(buf),
                        "Free drinks for the %s troops. They'll remember "
                        "your generosity.",
                        race_str);
        log_message(&w->log, buf, LOG_INFO);
        break;
    case 2: /* charge half */
        b->drinks[DRINK_ALE].inventory.amount -= 10;
        b->drinks[DRINK_WINE_APPLE].inventory.amount -= 2;
        b->drinks[DRINK_WINE_GRAPE].inventory.amount -= 2;
        if (rand() % 2 == 0) {
            b->reputation += 0.05f;
            tavern_snprintf(buf, sizeof(buf),
                            "Half price it is. The %s soldiers pay without "
                            "complaint.",
                            race_str);
            log_message(&w->log, buf, LOG_INFO);
        } else {
            b->reputation -= 0.10f;
            tavern_snprintf(buf, sizeof(buf),
                            "Half price. The %s sergeant mutters you're a "
                            "greedy innkeeper.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        break;
    case 3: /* refuse */
        if (rand() % 2 == 0) {
            b->reputation -= 0.10f;
            tavern_snprintf(buf, sizeof(buf),
                            "You refused the %s soldiers. They leave "
                            "grumbling but cause no trouble.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        } else {
            b->money -= 150.0f;
            b->reputation -= 0.30f;
            tavern_snprintf(buf, sizeof(buf),
                            "You refused them. The %s soldiers trash the "
                            "place on their way out. You pay for the damages.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        break;
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
}

void handle_war_refugees(int choice, Tavern *b, Town *t, const Kingdom *k,
                         World *w)
{
    const char *race_str = race_name(k->war_instigator_race);
    char buf[160];

    switch (choice) {
    case 1:                    /* welcome them */
        if (rand() % 10 < 6) { /* 60% */
            int i;
            b->reputation += 0.25f;
            for (i = 0; i < 15; i++) {
                citizen_spawn_for_kingdom(&t->population, k->dominant_race);
                t->population.citizens[t->population.count - 1].homeless = 1;
            }
            tavern_snprintf(buf, sizeof(buf),
                            "You sheltered refugees fleeing the %s war. Word "
                            "of your kindness spreads.",
                            race_str);
            log_message(&w->log, buf, LOG_INFO);
        } else {
            b->reputation -= 0.10f;
            log_message(
                &w->log,
                "Regulars are annoyed by the crowded tavern and stop coming.",
                LOG_WARN);
        }
        break;
    case 2:                    /* charge entry */
        if (rand() % 10 < 7) { /* 70% */
            b->money += 300.0f;
            b->reputation -= 0.05f;
            log_message(&w->log,
                        "You charged the refugees. Business is business.",
                        LOG_INFO);
        } else {
            b->money += 300.0f;
            b->reputation -= 0.25f;
            log_message(&w->log,
                        "Word got out you squeezed desperate refugees for "
                        "coin. People are disgusted.",
                        LOG_WARN);
        }
        break;
    case 3: /* turn away */
        if (rand() % 2 == 0) {
            b->reputation += 0.05f;
            log_message(&w->log,
                        "A few regulars agree: no room for more. Rep holds.",
                        LOG_INFO);
        } else {
            b->reputation -= 0.40f;
            tavern_snprintf(buf, sizeof(buf),
                            "Turning away refugees during a %s war. Word "
                            "spreads you're heartless.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        break;
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
}

/* attackers come by the tavern */
void handle_war_attack(int choice, Tavern *b, const Kingdom *k, World *w)
{
    const char *race_str = race_name(k->war_instigator_race);
    char buf[160];

    switch (choice) {
    case 1:                    /* play cool */
        if (rand() % 2 == 0) { /* they don't harm you */
            tavern_snprintf(buf, sizeof(buf),
                            "You played cool when the %s attackers came. They "
                            "just passed by.",
                            race_str);
            log_message(&w->log, buf, LOG_INFO);
        } else {
            b->money -= 500;
            tavern_snprintf(buf, sizeof(buf),
                            "The %s attackers decided to harm your tavern. You "
                            "pay for the damage.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        break;
    case 2:                    /* attack them */
        if (rand() % 2 == 0) { /* they run */
            b->reputation += 0.50f;
            tavern_snprintf(buf, sizeof(buf),
                            "Townsfolk see you fighting the %s troops and "
                            "decide to help you.",
                            race_str);
            log_message(&w->log, buf, LOG_INFO);
        } else {
            b->reputation += 0.05f;
            b->money -= 1000;
            tavern_snprintf(buf, sizeof(buf),
                            "You get beaten by the %s troops, still, people "
                            "saw what you did and you gained some reputation.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        break;
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
}

void random_event(World *w)
{
    int i;

    for (i = 0; i < w->kingdom_count; i++) {
        Kingdom *k = &w->kingdoms[i];
        int town_idx;
        int citizen_idx;
        int war_started = 0;

        if (k->at_war)
            continue;

        for (town_idx = 0; town_idx < k->town_count && !war_started;
             town_idx++) {
            Town *t = &k->towns[town_idx];
            for (citizen_idx = 0; citizen_idx < t->population.count;
                 citizen_idx++) {
                const Citizen *c = &t->population.citizens[citizen_idx];
                float spark;

                if (!c->alive)
                    continue;

                spark = WAR_SPARK_BASE * (0.2f + c->anger * 2.0f) *
                        race_war_weight(c->race);
                if (frand() < spark) {
                    event_war(k, w, c->race);
                    war_started = 1;
                    break;
                }
            }
        }
    }
}

/* AI taverns have no interactive UI, so a fight/vomit/steal there is
   resolved on the spot with a random choice instead of going through
   World.pending_event (which only the player's tavern can present). */
static void ai_handle_fight(Tavern *b, World *w, int tavern_id, enum Race race)
{
    char buf[128];
    int choice = rand() % 3;

    if (choice == 0) {
        b->money -= 50.0f;
        b->reputation -= 0.15f;
    } else if (choice == 1) {
        if (rand() % 2 == 0) {
            b->reputation += 0.30f;
            b->rumor += 0.30f;
        } else {
            b->money -= FIGHT_MEDICAL_COST;
        }
    } else {
        b->reputation -= 0.30f;
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
    b->rumor = CLAMP(b->rumor, 0.0f, 1.0f);

    tavern_snprintf(buf, sizeof(buf),
                    "A %s patron started a brawl at tavern #%d.",
                    race_name(race), tavern_id);
    log_message(&w->log, buf, LOG_INFO);
}

static void ai_handle_vomit(Tavern *b, World *w, int tavern_id, enum Race race)
{
    char buf[128];
    int choice = rand() % 3;

    if (choice == 0) {
        b->handsomeness -= 0.20f;
        b->reputation -= 0.30f;
        b->rumor -= 0.30f;
    } else if (choice == 1) {
        b->money -= 500.0f;
        b->reputation += 0.30f;
        b->rumor += 0.30f;
    } else {
        b->reputation -= 0.30f;
    }
    b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
    b->rumor = CLAMP(b->rumor, 0.0f, 1.0f);

    tavern_snprintf(buf, sizeof(buf),
                    "A %s patron puked all over tavern #%d.",
                    race_name(race), tavern_id);
    log_message(&w->log, buf, LOG_INFO);
}

static void ai_handle_steal(Tavern *b, World *w, int tavern_id, enum Race race)
{
    char buf[128];
    int choice = rand() % 3;

    handle_steal(choice + 1, b, w, race);

    tavern_snprintf(buf, sizeof(buf),
                    "A %s thief tried their luck at tavern #%d.",
                    race_name(race), tavern_id);
    log_message(&w->log, buf, LOG_INFO);
}

void evaluate_customer_events(Kingdom *k, Town *t, World *w, int tavern_id,
                              const DayResult *day)
{
    Tavern *b = &t->taverns[tavern_id];
    int is_player_tavern =
        (k->id == w->player_kingdom_id && t->id == k->player_town_id &&
         tavern_id == t->player_tavern_id);

    if (is_player_tavern) {
        char buf[128];
        if (w->pending_event != EVENT_NONE)
            return;

        if (day->fight_instigator_idx >= 0) {
            Citizen *c1 = &t->population.citizens[day->fight_instigator_idx];
            if (day->fight_target_idx >= 0) {
                Citizen *c2 = &t->population.citizens[day->fight_target_idx];
                if (c1->alive && c2->alive)
                    religion_fight_convert(c1, c2);
            }
            tavern_snprintf(buf, sizeof(buf),
                            "A %s patron started a brawl in your tavern!",
                            race_name(c1->race));
            log_message(&w->log, buf, LOG_WARN);
            event_fight(w, c1->race);
        } else if (day->vomit_citizen_idx >= 0) {
            Citizen *c = &t->population.citizens[day->vomit_citizen_idx];
            tavern_snprintf(buf, sizeof(buf),
                            "A %s patron puked in your tavern!",
                            race_name(c->race));
            log_message(&w->log, buf, LOG_WARN);
            event_vomit(w, c->race);
        } else if (day->thief_citizen_idx >= 0) {
            Citizen *c = &t->population.citizens[day->thief_citizen_idx];
            tavern_snprintf(buf, sizeof(buf),
                            "A %s patron tried to steal booze!",
                            race_name(c->race));
            log_message(&w->log, buf, LOG_WARN);
            event_steal(w, c->race);
        }
        return;
    }

    if (day->fight_instigator_idx >= 0) {
        Citizen *c1 = &t->population.citizens[day->fight_instigator_idx];
        if (day->fight_target_idx >= 0) {
            Citizen *c2 = &t->population.citizens[day->fight_target_idx];
            if (c1->alive && c2->alive)
                religion_fight_convert(c1, c2);
        }
        ai_handle_fight(b, w, tavern_id, c1->race);
    } else if (day->vomit_citizen_idx >= 0) {
        Citizen *c = &t->population.citizens[day->vomit_citizen_idx];
        ai_handle_vomit(b, w, tavern_id, c->race);
    } else if (day->thief_citizen_idx >= 0) {
        Citizen *c = &t->population.citizens[day->thief_citizen_idx];
        ai_handle_steal(b, w, tavern_id, c->race);
    }
}
