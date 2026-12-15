/*
 *
 * ui.c for "Tavern"
 *
 * Copyright 2026 terra2o and contributors
 *
 * Licensed under GPLv3
 *
 */

#include <ctype.h>
#include <curses.h>
#include <stdlib.h>
#include <string.h>

#include "employee.h"
#include "event.h"
#include "game_state.h"
#include "log.h"
#include "religion.h"
#include "ui.h"

#define COLOR_MONEY 1
#define COLOR_WARNING 2
#define COLOR_YELLOW 3
#define COLOR_NORMAL 4
#define COLOR_IMPORTANT 5

#define EMPTY ' '
#define PLAYER '@'
#define APPLE 'A'
#define GRAPE 'G'

/* Display names for each DrinkType, in enum order. Used anywhere a
   drink needs a label instead of a hardcoded string, the overview
   board, the supplier screen, and the wine buy/price log messages. */
static const char *const DRINK_NAMES[DRINK_COUNT] = {"Ale", "Apple wine",
                                                     "Grape wine"};
static const char *const FOOD_NAMES[FOOD_COUNT] = {"Bread", "Meat stew"};
static const char *const ROLE_NAMES[] = {"Bartender", "Waiter", "Cook",
                                         "Cleaner"};

#define STRING_ARRAY_MAX 32
#define STRING_ARRAY_LEN 256
#define PUSH_STR(arr, count, s)                                                \
    strncpy((arr)[(count)++], (s), STRING_ARRAY_LEN - 1)
/*
 * Global string array for
 * typing stuff inside boxes.
 * Gets cleared everytime we
 * call `draw_centered_box()`
 */
char string_array[STRING_ARRAY_MAX][STRING_ARRAY_LEN];
int string_array_count = 0;

/*
 * Rows 0-10 are needed by the left/right status and action panels
 * (each panel is laid out as two inner columns to stay compact).
 * On short terminals a fixed LOG_HEIGHT would push the log over
 * that content, so shrink the log (down to a small floor) instead.
 */
#define PANEL_CONTENT_ROWS 11
#define LOG_MIN_HEIGHT 4

static int get_log_height(int max_y)
{
    int h = max_y - PANEL_CONTENT_ROWS;
    if (h > LOG_HEIGHT)
        h = LOG_HEIGHT;
    if (h < LOG_MIN_HEIGHT)
        h = LOG_MIN_HEIGHT;
    return h;
}

/* Initialize UI state */
void ui_state_init(UiState *state)
{
    state->mode = UI_MODE_NORMAL;
    state->log_scroll_offset = 0;
    state->pending_action = (Action)0;
    memset(&state->number_input, 0, sizeof(state->number_input));
    state->fight.resolved = 0;
    state->vomit.resolved = 0;
    state->steal.resolved = 0;
    state->cat_trouble.resolved = 0;
    state->supplier.selected = 0;
    state->selected_employee = 0;
    memset(&state->collect, 0, sizeof(state->collect));
    state->pending_wine = WINE_APPLE;
    memset(state->wine_prompt_buf, 0, sizeof(state->wine_prompt_buf));
}

int color_for_severity(LogSeverity s)
{
    switch (s) {
    case LOG_INFO:
        return 4;
    case LOG_IMPORTANT:
        return 5;
    case LOG_WARN:
        return 3;
    case LOG_ERROR:
        return 3;
    }
    return 0;
}

void draw_log(const MessageLog *log, int max_x, int max_y, int scroll_offset)
{
    int log_height = get_log_height(max_y);
    int start_y = max_y - log_height;
    int lines_to_show = log_height - 1;
    int start = log->count - lines_to_show - scroll_offset;
    int max_start = log->count - lines_to_show;
    int y;
    int x;
    int i;

    /* separator */
    for (x = 0; x < max_x; x++)
        mvaddch(start_y, x, ACS_HLINE);

    if (start < 0)
        start = 0;
    if (max_start < 0)
        max_start = 0;
    if (start > max_start)
        start = max_start;

    y = start_y + 1;

    for (i = start; i < log->count && y < max_y; i++) {
        attron(COLOR_PAIR(log->lines[i].color_pair));
        mvprintw(y++, 2, "%.*s", max_x - 4, log->lines[i].text);
        attroff(COLOR_PAIR(log->lines[i].color_pair));
    }
}

void init_colors(void)
{
    start_color();
#ifdef TAVERN_DEFAULT_COLORS
    use_default_colors();
#endif /* TAVERN_DEFAULT_COLORS */
    init_pair(COLOR_MONEY, COLOR_GREEN, -1);
    init_pair(COLOR_WARNING, COLOR_RED, -1);
    init_pair(COLOR_YELLOW, COLOR_YELLOW, -1);
    init_pair(COLOR_NORMAL, COLOR_WHITE, -1);
    init_pair(COLOR_IMPORTANT, COLOR_BLUE, -1);
}

void string_array_clear(void)
{
    memset(string_array, 0, sizeof(string_array));
    string_array_count = 0;
}

static void draw_box_border(int box_x, int box_y, int box_w, int box_h)
{
    int x, y;

    mvaddch(box_y, box_x, ACS_ULCORNER);
    mvaddch(box_y, box_x + box_w - 1, ACS_URCORNER);
    mvaddch(box_y + box_h - 1, box_x, ACS_LLCORNER);
    mvaddch(box_y + box_h - 1, box_x + box_w - 1, ACS_LRCORNER);

    for (x = box_x + 1; x < box_x + box_w - 1; x++) {
        mvaddch(box_y, x, ACS_HLINE);
        mvaddch(box_y + box_h - 1, x, ACS_HLINE);
    }
    for (y = box_y + 1; y < box_y + box_h - 1; y++) {
        mvaddch(y, box_x, ACS_VLINE);
        mvaddch(y, box_x + box_w - 1, ACS_VLINE);
    }

    /* Clear interior */
    for (y = box_y + 1; y < box_y + box_h - 1; y++)
        for (x = box_x + 1; x < box_x + box_w - 1; x++)
            mvaddch(y, x, ' ');
}

void draw_centered_box(int box_w, int box_h, int max_x, int max_y, char *title)
{
    int box_x = (max_x - box_w) / 2;
    int box_y = (max_y - get_log_height(max_y) - box_h) / 2;
    int i;

    if (box_x < 0)
        box_x = 0;
    if (box_y < 0)
        box_y = 0;

    draw_box_border(box_x, box_y, box_w, box_h);

    attron(A_BOLD | COLOR_PAIR(COLOR_WARNING));
    mvprintw(box_y + 1, box_x + 2, "%s", title);
    attroff(A_BOLD | COLOR_PAIR(COLOR_WARNING));

    for (i = 0; i < string_array_count; i++)
        mvprintw(box_y + 3 + i, box_x + 2, "%.*s", box_w - 4, string_array[i]);

    string_array_clear();
}

void draw_ui(Tavern *b, int day, int action_num, int actions_per_day, Town *t,
             Kingdom *k, World *w, UiState *ui_state, WarState *war)
{
    int max_x, max_y;
    int usable_height;
    int left_width;
    int right_start;
    int left_col2_x;
    int left_panel_y;
    int color;
    int total_wine;
    float inf_pct;
    int inf_color;
    int cat_alive, cat_drunk;
    int days_since_bowl;
    float avg_thirst, avg_addiction, avg_anger;
    int right_width;
    int right_col2_x;
    int merchant_idx;
    int drink_idx;
    int employee_idx;
    int divider_y;
    int start_min, end_min;
    int cur_h, cur_m, end_h, end_m;
    float dur_h;
    float total_wages;

    getmaxyx(stdscr, max_y, max_x);
    usable_height = max_y - get_log_height(max_y);

    erase();

    start_min = tavern_action_start_minute(action_num, actions_per_day);
    end_min = tavern_action_end_minute(action_num, actions_per_day);
    cur_h = start_min / 60;
    cur_m = start_min % 60;
    end_h = end_min / 60;
    end_m = end_min % 60;
    dur_h = tavern_action_duration_hours(actions_per_day);

    left_width = max_x / 2 - 1;
    right_start = left_width + 1;

    /* --- LEFT PANEL: Status --- */
    /* Two inner columns keep this panel compact as more stats get added. */
    left_col2_x = left_width / 2 + 1;
    left_panel_y = 0; /* increment this everytime there's a new ROW (each row
                         holds 2 stats) */

    attron(A_BOLD);
    mvprintw(left_panel_y, 2, "DAY %d - %02d:%02d", day, cur_h, cur_m);
    attroff(A_BOLD);

    color = (b->money >= 0) ? COLOR_MONEY : COLOR_WARNING;
    attron(COLOR_PAIR(color));
    mvprintw(left_panel_y, left_col2_x, "Money: $%.2f", b->money);
    attroff(COLOR_PAIR(color));

    total_wine = b->drinks[DRINK_WINE_APPLE].inventory.amount +
                 b->drinks[DRINK_WINE_GRAPE].inventory.amount;
    mvprintw(++left_panel_y, 2, "Ale: %d mugs ($%.2f)",
             b->drinks[DRINK_ALE].inventory.amount, b->drinks[DRINK_ALE].price);
    mvprintw(left_panel_y, left_col2_x, "Total Wine: %d", total_wine);

    mvprintw(++left_panel_y, 2, "Bread: %d ($%.2f)",
             b->foods[FOOD_BREAD].inventory.amount, b->foods[FOOD_BREAD].price);
    mvprintw(left_panel_y, left_col2_x, "Stew: %d ($%.2f)",
             b->foods[FOOD_STEW].inventory.amount, b->foods[FOOD_STEW].price);

    mvprintw(++left_panel_y, 2, "Apples: %d",
             b->fruits[FRUIT_APPLE].inventory.amount);
    mvprintw(left_panel_y, left_col2_x, "Grapes: %d",
             b->fruits[FRUIT_GRAPE].inventory.amount);

    mvprintw(++left_panel_y, 2, "Employees: %d/%d", b->employee_count,
             b->tavern_size * EMPLOYEES_PER_TAVERN_SIZE);
    mvprintw(left_panel_y, left_col2_x, "Tavern size: %d", b->tavern_size);

    color = (b->reputation < 0.3f) ? COLOR_YELLOW : COLOR_NORMAL;
    attron(COLOR_PAIR(color));
    mvprintw(++left_panel_y, 2, "Reputation: %.2f", b->reputation);
    attroff(COLOR_PAIR(color));
    mvprintw(left_panel_y, left_col2_x, "Quality: %.2f/%.2f", b->quality_actual,
             b->quality_perceived);

    mvprintw(++left_panel_y, 2, "Rumor: %.2f", b->rumor);
    mvprintw(left_panel_y, left_col2_x, "Consistency: %.2f", b->consistency);

    mvprintw(++left_panel_y, 2, "Handsomeness: %.2f", b->handsomeness);
    mvprintw(left_panel_y, left_col2_x, "Population: %d",
             t->population.alive_count);

    mvprintw(++left_panel_y, 2, "Pathway dirt: %d/7",
             (w->day - b->last_pathway_clean_day));

    inf_pct = (k->inflation_rate - 1.0f) * 100.0f;
    inf_color = (inf_pct >= 25.0f)   ? COLOR_WARNING
                : (inf_pct >= 10.0f) ? COLOR_YELLOW
                                     : COLOR_NORMAL;
    attron(COLOR_PAIR(inf_color));
    mvprintw(left_panel_y, left_col2_x, "Inflation: +%.1f%%", inf_pct);
    attroff(COLOR_PAIR(inf_color));

    animals_stats(&t->cats, &cat_alive, &cat_drunk);
    days_since_bowl = w->day - b->last_water_bowl_day;
    mvprintw(++left_panel_y, 2, "Water bowl: %s",
             (b->is_water_bowl_outside && days_since_bowl < 3) ? "fresh"
                                                               : "dry/none");
    mvprintw(left_panel_y, left_col2_x, "Cats: %d (%d drunk)", cat_alive,
             cat_drunk);

    population_stats(&t->population, &avg_thirst, &avg_addiction, &avg_anger);
    mvprintw(++left_panel_y, 2, "Town thirst: %.0f%%", avg_thirst * 100.0f);
    mvprintw(left_panel_y, left_col2_x, "Town addiction: %.0f%%",
             avg_addiction * 100.0f);
    mvprintw(++left_panel_y, 2, "Town anger: %.0f%%", avg_anger * 100.0f);

    {
        int town_rel = town_get_majority_religion(t);
        mvprintw(++left_panel_y, 2, "Tavern Rel: %s",
                 b->religion_id >= 0 ? g_religions[b->religion_id].name
                                     : "None");
        mvprintw(left_panel_y, left_col2_x, "Town Rel: %s",
                 town_rel >= 0 ? g_religions[town_rel].name : "None");
        mvprintw(++left_panel_y, 2, "Kingdom Rel: %s",
                 k->religion_id >= 0 ? g_religions[k->religion_id].name
                                     : "None");
    }

    if (k->at_war) {
        const char *war_race = race_name(k->war_instigator_race);
        attron(A_BOLD | COLOR_PAIR(COLOR_WARNING));
        if (k->our_kingdom_attack)
            mvprintw(++left_panel_y, 2,
                     "** AT WAR (%s war, kingdom attacking) **", war_race);
        else
            mvprintw(++left_panel_y, 2,
                     "** AT WAR (%s war, kingdom defending) **", war_race);
        attroff(A_BOLD | COLOR_PAIR(COLOR_WARNING));
    }

    /* Draw left panel border */
    for (divider_y = 0; divider_y < usable_height; divider_y++)
        mvaddch(divider_y, left_width, ACS_VLINE);

    /* --- RIGHT PANEL: Actions --- */
    /* Same two-inner-column treatment as the left panel. */
    right_width = max_x - right_start;
    right_col2_x = right_start + right_width / 2;

    attron(A_BOLD);
    mvprintw(0, right_start + 2,
             "ACTIONS (%d/%d) [%02d:%02d-%02d:%02d] (%.1fh)", action_num,
             actions_per_day, cur_h, cur_m, end_h, end_m, dur_h);
    attroff(A_BOLD);

    mvprintw(2, right_start + 2, "1 - Skin care");
    mvprintw(2, right_col2_x, "2 - Clean shop");
    mvprintw(3, right_start + 2, "3 - Talk to townsfolk");
    mvprintw(3, right_col2_x, "4 - Check drink quality");
    mvprintw(4, right_start + 2, "5 - Advertise");
    mvprintw(4, right_col2_x, "6 - Clean pathway");
    mvprintw(5, right_start + 2, "7 - Buy ale ($%.2f/mug)",
             merchant_quote_price(b->supplier, b, DRINK_ALE));
    mvprintw(5, right_col2_x, "8 - Buy wine");
    mvprintw(6, right_start + 2, "W - Adjust ale price");
    mvprintw(6, right_col2_x, "E - Adjust wine price");
    mvprintw(7, right_start + 2, "S - View/switch suppliers");
    mvprintw(7, right_col2_x, "Q - Quit game");
    mvprintw(8, right_start + 2, "9 - Collect fruits");
    mvprintw(8, right_col2_x, "M - Make wines with fruits");

    mvprintw(9, right_start + 2, "P - Hire employee");
    mvprintw(9, right_col2_x, "X - Expand tavern ($%.2f)",
             TAVERN_EXPAND_BASE_COST * b->tavern_size * k->inflation_rate);

    mvprintw(10, right_start + 2, "D - Overview");
    mvprintw(10, right_col2_x, "B - Place water bowl outside");
    mvprintw(11, right_start + 2, "R - Set Religion");

    /* --- BOTTOM LOG AREA (always drawn with scroll_offset support) --- */
    draw_log(&w->log, max_x, max_y, ui_state->log_scroll_offset);

    if (ui_state->mode == UI_MODE_COLLECT) {
        draw_collecting_game(b, ui_state);
    }

    /* --- NUMBER INPUT OVERLAY (if in input mode) --- */
    if (ui_state->mode == UI_MODE_NUMBER_INPUT) {
        NumberInputState *ni = &ui_state->number_input;
        int input_y = max_y - 8;

        /* TODO: make this *not* transparent */
        /* Semi-transparent overlay effect using windows */
        attron(A_DIM);
        mvprintw(input_y, 2, "%s", ni->prompt);
        mvprintw(input_y + 1, 2, "Value: ");

        /* Print buffer with highlight */
        attron(A_REVERSE);
        mvprintw(input_y + 1, 9, "%-20s", ni->buffer);
        attroff(A_REVERSE);
        attroff(A_DIM);

        mvprintw(input_y + 3, 2, "Enter number and press ENTER");
        mvprintw(input_y + 4, 2, "Press ESC to cancel");
        mvprintw(input_y + 5, 2, "UP/DOWN: scroll log");
    }

    if (ui_state->mode == UI_MODE_RELIGION) {
        int r_y = max_y - 12;
        attron(A_BOLD);
        mvprintw(r_y, 2, "=== CHOOSE TAVERN RELIGION ===");
        attroff(A_BOLD);
        mvprintw(r_y + 1, 2, "1 - Earth (20%% cheaper wine)");
        mvprintw(r_y + 2, 2, "2 - Sun (20%% cheaper ale)");
        mvprintw(r_y + 3, 2, "3 - Rainbow (Sell drinks 20%% higher)");
        mvprintw(r_y + 4, 2, "4 - Moon (+30%% fights, never lose fights)");
        mvprintw(r_y + 5, 2, "5 - Discipline (No fights)");
        mvprintw(r_y + 6, 2, "0 - None (Clear religion)");
        mvprintw(r_y + 8, 2, "Press 1-5 or 0, or ESC/Q to cancel.");
    }

    /* --- FIGHT EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_FIGHT) {
        char msg[128];
        char title[96];
        const char *race_str = race_name((enum Race)w->pending_event_race);
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg),
                        "A %s patron started a brawl in your tavern!",
                        race_str);
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Call the guard   ($50, rep -0.15)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Break it up      (rep +0.30, risky)");
        PUSH_STR(string_array, string_array_count,
                 "3 - Ignore it        (rep -0.30)");

        tavern_snprintf(title, sizeof(title), "!! A %s BRAWL HAS BEGUN !!",
                        race_str);
        draw_centered_box(56, 11, max_x, max_y, title);
    }
    /* --- VOMIT EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_VOMIT) {
        char msg[128];
        char title[96];
        const char *race_str = race_name((enum Race)w->pending_event_race);
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg), "A %s patron puked everywhere!",
                        race_str);
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Clean it up yourself    (-20 handsomeness, rep -0.30)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Pay someone to clean it ($500, rep +0.30)");
        PUSH_STR(
            string_array, string_array_count,
            "3 - Ignore it               (-50 customers next day, rep -0.30)");

        tavern_snprintf(title, sizeof(title), "!! A %s PUKED EVERYWHERE !!",
                        race_str);
        draw_centered_box(56, 12, max_x, max_y, title);
    }
    /* --- STEAL EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_STEAL) {
        char msg[128];
        char title[96];
        const char *race_str = race_name((enum Race)w->pending_event_race);
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg),
                        "A %s patron is trying to steal some booze!",
                        race_str);
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Punch him in the face (rep +0.30, risky)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Call the guard        ($50, rep -0.15)");
        PUSH_STR(string_array, string_array_count,
                 "3 - Ignore it             ($200)");

        tavern_snprintf(title, sizeof(title),
                        "!! A %s IS TRYING TO STEAL BOOZE !!", race_str);
        draw_centered_box(56, 12, max_x, max_y, title);
    }
    /* --- CAT TROUBLE EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_CAT_TROUBLE) {
        string_array_count = 0;
        PUSH_STR(string_array, string_array_count,
                 "A drunk cat snuck in and is knocking mugs off the tables.");
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Scoop it up and toss it outside (rep -0.05)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Pay someone to deal with it     ($30, rep +0.05)");
        PUSH_STR(string_array, string_array_count,
                 "3 - Ignore it                       (rep -0.20, risky)");

        draw_centered_box(56, 11, max_x, max_y, "!! A DRUNK CAT IS LOOSE !!");
    }
    /* --- WAR SOLDIERS EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_WAR_SOLDIERS) {
        char msg[128];
        string_array_count = 0;
        tavern_snprintf(
            msg, sizeof(msg),
            "A squad of %s soldiers marches in demanding free drinks.",
            race_name(k->war_instigator_race));
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Give them free drinks  ($200, rep +0.20)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Charge them half price ($100, rep +0.05)");
        PUSH_STR(string_array, string_array_count,
                 "3 - Refuse them            (rep -0.30, risky)");

        draw_centered_box(64, 11, max_x, max_y, "!! SOLDIERS DEMAND DRINKS !!");
    }
    /* --- WAR REFUGEES EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_WAR_REFUGEES) {
        char msg[128];
        string_array_count = 0;
        tavern_snprintf(
            msg, sizeof(msg),
            "Refugees from the %s war seek shelter in your tavern.",
            race_name(k->war_instigator_race));
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1 - Welcome them (rep +0.25, pop +15)");
        PUSH_STR(string_array, string_array_count,
                 "2 - Charge entry ($300, rep -0.10)");
        PUSH_STR(string_array, string_array_count,
                 "3 - Turn them away (rep -0.40)");

        draw_centered_box(64, 11, max_x, max_y, "!! WAR REFUGEES ARRIVE !!");
    }
    /* --- WAR EVENT OVERLAY --- */
    if (ui_state->mode == UI_MODE_WAR && war->our_kingdom_attack == 1) {
        char title[96];
        char msg[128];
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg),
                        "%s citizens in your kingdom started a war!",
                        race_name(war->instigator_race));
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1. Support your kingdom  (risky)");
        PUSH_STR(string_array, string_array_count,
                 "2. Support the defenders (uncertain)");
        PUSH_STR(string_array, string_array_count,
                 "3. Ignore it             (rep -0.50, not risky)");

        tavern_snprintf(title, sizeof(title),
                        "!! %s WAR STARTED BY YOUR KINGDOM !!",
                        race_name(war->instigator_race));
        draw_centered_box(64, 12, max_x, max_y, title);
    } else if (ui_state->mode == UI_MODE_WAR && war->our_kingdom_attack == 0) {
        char title[96];
        char msg[128];
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg),
                        "%s forces from another kingdom are attacking!",
                        race_name(war->instigator_race));
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1. Support your kingdom  (not THAT risky)");
        PUSH_STR(string_array, string_array_count,
                 "2. Support the attackers (risky)");
        PUSH_STR(string_array, string_array_count,
                 "3. Ignore it             (rep -0.50, not risky)");

        tavern_snprintf(title, sizeof(title),
                        "!! %s FORCES ATTACK YOUR KINGDOM !!",
                        race_name(war->instigator_race));
        draw_centered_box(64, 12, max_x, max_y, title);
    }

    /* --- SUPPLIER SCREEN --- */
    if (ui_state->mode == UI_MODE_SUPPLIER) {
        string_array_count = 0;
        PUSH_STR(string_array, string_array_count,
                 "UP/DOWN to pick, ENTER to switch, ESC to cancel.");
        PUSH_STR(string_array, string_array_count, "");
        for (merchant_idx = 0; merchant_idx < t->merchant_count;
             merchant_idx++) {
            const Merchant *m = &t->merchants[merchant_idx];
            char line[160];
            char marker =
                (merchant_idx == ui_state->supplier.selected) ? '>' : ' ';
            char current = (merchant_idx == b->supplier_id) ? '*' : ' ';
            int off = tavern_snprintf(
                line, sizeof(line), "%c%c #%d  qual %.2f  risk %.2f", marker,
                current, merchant_idx, m->quality, m->instability);
            for (drink_idx = 0;
                 drink_idx < DRINK_COUNT && off < (int)sizeof(line);
                 drink_idx++) {
                off += tavern_snprintf(line + off, sizeof(line) - off,
                                       "  %s $%.2f (stock %d)",
                                       DRINK_NAMES[drink_idx],
                                       merchant_quote_price(m, b, drink_idx),
                                       merchant_available_stock(m, drink_idx));
            }
            if (off < (int)sizeof(line))
                tavern_snprintf(line + off, sizeof(line) - off, "  favor %.2f",
                                m->tavern_favor[b->id]);
            PUSH_STR(string_array, string_array_count, line);
        }
        draw_centered_box(max_x - 2, 8 + t->merchant_count, max_x, max_y,
                          "SUPPLIERS  (* = current)");
    }

    /* --- WINE VARIETY PROMPT --- */
    if (ui_state->mode == UI_MODE_WINE_VARIETY) {
        string_array_count = 0;
        PUSH_STR(string_array, string_array_count, "A - Apple wine");
        PUSH_STR(string_array, string_array_count, "G - Grape wine");
        PUSH_STR(string_array, string_array_count, "ESC - cancel");
        draw_centered_box(40, 7, max_x, max_y, "WHICH WINE?");
    }

    /* --- HIRE ROLE PROMPT --- */
    if (ui_state->mode == UI_MODE_HIRE_ROLE) {
        string_array_count = 0;
        PUSH_STR(string_array, string_array_count, "1 - Bartender");
        PUSH_STR(string_array, string_array_count, "2 - Waiter");
        PUSH_STR(string_array, string_array_count, "3 - Cook");
        PUSH_STR(string_array, string_array_count, "4 - Cleaner");
        PUSH_STR(string_array, string_array_count, "ESC - Cancel");
        draw_centered_box(40, 9, max_x, max_y, "HIRE EMPLOYEE");
    }

    /* --- OVERVIEW BOARD --- */
    if (ui_state->mode == UI_MODE_DETAIL) {
        char line[128];
        int max_visible = 8;
        int start_idx = 0;
        int end_idx = 0;

        total_wages = 0.0f;
        for (employee_idx = 0; employee_idx < b->employee_count;
             employee_idx++) {
            total_wages +=
                (float)b->employees[employee_idx].wage_cents / 100.0f;
        }

        string_array_count = 0;
        PUSH_STR(string_array, string_array_count,
                 "ESC: Close | UP/DOWN: Select | ENTER: Duty | F: Fire");
        PUSH_STR(
            string_array, string_array_count,
            "------------------------------------------------------------");
        PUSH_STR(string_array, string_array_count, "[INVENTORY]");
        tavern_snprintf(
            line, sizeof(line), "  %-11s $%.2f (%d)  |  %-10s $%.2f (%d)",
            DRINK_NAMES[DRINK_ALE], b->drinks[DRINK_ALE].price,
            b->drinks[DRINK_ALE].inventory.amount, FOOD_NAMES[FOOD_BREAD],
            b->foods[FOOD_BREAD].price, b->foods[FOOD_BREAD].inventory.amount);
        PUSH_STR(string_array, string_array_count, line);
        tavern_snprintf(
            line, sizeof(line), "  %-11s $%.2f (%d)  |  %-10s $%.2f (%d)",
            DRINK_NAMES[DRINK_WINE_APPLE], b->drinks[DRINK_WINE_APPLE].price,
            b->drinks[DRINK_WINE_APPLE].inventory.amount, FOOD_NAMES[FOOD_STEW],
            b->foods[FOOD_STEW].price, b->foods[FOOD_STEW].inventory.amount);
        PUSH_STR(string_array, string_array_count, line);
        tavern_snprintf(line, sizeof(line), "  %-11s $%.2f (%d)",
                        DRINK_NAMES[DRINK_WINE_GRAPE],
                        b->drinks[DRINK_WINE_GRAPE].price,
                        b->drinks[DRINK_WINE_GRAPE].inventory.amount);
        PUSH_STR(string_array, string_array_count, line);

        PUSH_STR(
            string_array, string_array_count,
            "------------------------------------------------------------");
        if (b->employee_count == 0) {
            PUSH_STR(string_array, string_array_count, "[EMPLOYEES]");
            PUSH_STR(string_array, string_array_count,
                     "  No employees hired yet. (Press P to hire)");
        } else {
            if (b->employee_count > max_visible) {
                start_idx = ui_state->selected_employee - (max_visible / 2);
                if (start_idx + max_visible > b->employee_count)
                    start_idx = b->employee_count - max_visible;
                if (start_idx < 0)
                    start_idx = 0;

                end_idx = start_idx + max_visible;
                if (end_idx > b->employee_count)
                    end_idx = b->employee_count;

                tavern_snprintf(
                    line, sizeof(line), "[EMPLOYEES] (%d/%d)%s",
                    ui_state->selected_employee + 1, b->employee_count,
                    (start_idx > 0 && end_idx < b->employee_count) ? " ^ v"
                    : (start_idx > 0)                              ? " ^"
                    : (end_idx < b->employee_count)                ? " v"
                                                                   : "");
                PUSH_STR(string_array, string_array_count, line);
            } else {
                start_idx = 0;
                end_idx = b->employee_count;
                PUSH_STR(string_array, string_array_count, "[EMPLOYEES]");
            }

            PUSH_STR(string_array, string_array_count,
                     "   # Role       Wage   Nrg Mrl Sp/Sk/St  Status");
            for (employee_idx = start_idx; employee_idx < end_idx;
                 employee_idx++) {
                const Employee *emp = &b->employees[employee_idx];
                float wage = (float)emp->wage_cents / 100.0f;
                char marker =
                    (employee_idx == ui_state->selected_employee) ? '>' : ' ';
                tavern_snprintf(
                    line, sizeof(line),
                    "%c %2d %-9s  $%5.2f %3d %3d %2d/%2d/%2d  %s", marker,
                    employee_idx + 1, ROLE_NAMES[emp->role], wage, emp->energy,
                    emp->stats.morale, emp->stats.speed, emp->stats.skill,
                    emp->stats.stamina, emp->on_duty ? "On Duty" : "Resting");
                PUSH_STR(string_array, string_array_count, line);
            }
            tavern_snprintf(line, sizeof(line), "  Total daily wages: $%.2f",
                            total_wages);
            PUSH_STR(string_array, string_array_count, line);
        }
        draw_centered_box(64, string_array_count + 4, max_x, max_y,
                          "TAVERN OVERVIEW");
    }

    if (ui_state->mode == UI_MODE_WAR_ATTACK) {
        char title[96];
        char msg[128];
        string_array_count = 0;
        tavern_snprintf(msg, sizeof(msg),
                        "%s troops from the rival side come by your tavern.",
                        race_name(k->war_instigator_race));
        PUSH_STR(string_array, string_array_count, msg);
        PUSH_STR(string_array, string_array_count, "What do you do?");
        PUSH_STR(string_array, string_array_count, "");
        PUSH_STR(string_array, string_array_count,
                 "1. Play it cool       (risky)");
        PUSH_STR(string_array, string_array_count,
                 "2. Go and attack them (very risky)");

        tavern_snprintf(title, sizeof(title),
                        "!! %s TROOPS APPROACH YOUR TAVERN !!",
                        race_name(k->war_instigator_race));
        draw_centered_box(64, 12, max_x, max_y, title);
    }

    refresh();
}

void draw_collecting_game(Tavern *b, UiState *ui_state)
{
    CollectState *s = &ui_state->collect;
    int max_x, max_y;
    int box_w, box_h, box_x, box_y;
    char title[64];
    int i;

    getmaxyx(stdscr, max_y, max_x);

    collect_tick(s);

    box_w = s->width + 2;
    box_h = s->height + 2;
    box_x = (max_x - box_w) / 2;
    box_y = (max_y - get_log_height(max_y) - box_h) / 2;

    draw_box_border(box_x, box_y, box_w, box_h);

    tavern_snprintf(title, sizeof(title), "COLLECT FRUITS (%d/%d)",
                    s->collected_count, COLLECT_MAX_FRUITS);
    attron(A_BOLD | COLOR_PAIR(COLOR_WARNING));
    mvprintw(box_y, box_x + 2, "%s", title);
    attroff(A_BOLD | COLOR_PAIR(COLOR_WARNING));

    for (i = 0; i < s->spawned_total; i++) {
        CollectFruit *f = &s->fruits[i];
        char glyph;
        if (!f->active)
            continue;
        glyph = (f->type == FRUIT_APPLE) ? APPLE : GRAPE;
        mvaddch(box_y + 1 + f->y, box_x + 1 + f->x, glyph);
    }

    mvaddch(box_y + 1 + s->player_y, box_x + 1 + s->player_x, PLAYER);

    (void)b;
}

/* Start number input mode, initializing the state. */
void ui_start_number_input(UiState *ui_state, const char *prompt, float min_val,
                           float max_val, int is_float)
{
    ui_state->mode = UI_MODE_NUMBER_INPUT;
    ui_state->number_input.prompt = prompt;
    ui_state->number_input.float_min_val = min_val;
    ui_state->number_input.float_max_val = max_val;
    ui_state->number_input.min_val = (int)min_val;
    ui_state->number_input.max_val = (int)max_val;
    ui_state->number_input.result = 0;
    ui_state->number_input.float_result = 0.0f;
    ui_state->number_input.is_float = is_float;
    ui_state->number_input.is_confirmed = 0;
    ui_state->number_input.buffer_idx = 0;
    memset(ui_state->number_input.buffer, 0,
           sizeof(ui_state->number_input.buffer));
}

/* Handle input while in number input mode */
static void ui_handle_number_input(int ch, UiState *ui_state, World *w)
{
    int max_x, max_y;
    int max_scroll;
    NumberInputState *ni;

    getmaxyx(stdscr, max_y, max_x);
    (void)max_x;
    max_scroll = w->log.count - (get_log_height(max_y) - 1);
    if (max_scroll < 0)
        max_scroll = 0;

    if (ui_state->log_scroll_offset > max_scroll)
        ui_state->log_scroll_offset = max_scroll;

    ni = &ui_state->number_input;

    if (ch == 27) {            /* ESC */
        ni->is_confirmed = -1; /* cancelled */
        ui_state->mode = UI_MODE_NORMAL;
    } else if (ch == '\n' || ch == '\r') {
        if (ni->buffer_idx == 0) {
            /* Empty input, ignore */
            return;
        }
        ni->buffer[ni->buffer_idx] = '\0';
        if (ni->is_float) {
            float val = (float)atof(ni->buffer);
            if (val >= ni->float_min_val && val <= ni->float_max_val) {
                ni->float_result = val;
                ni->is_confirmed = 1;
                ui_state->mode = UI_MODE_NORMAL;
            } else {
                ni->buffer_idx = 0;
                memset(ni->buffer, 0, sizeof(ni->buffer));
            }
        } else {
            int val = atoi(ni->buffer);
            if (val >= ni->min_val && val <= ni->max_val) {
                ni->result = val;
                ni->is_confirmed = 1; /* confirmed */
                ui_state->mode = UI_MODE_NORMAL;
            } else {
                /* Invalid range, reset for re-entry */
                ni->buffer_idx = 0;
                memset(ni->buffer, 0, sizeof(ni->buffer));
            }
        }
    } else if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
        if (ni->buffer_idx > 0) {
            ni->buffer_idx--;
            ni->buffer[ni->buffer_idx] = '\0';
        }
    } else if (isdigit(ch) && ni->buffer_idx < (int)sizeof(ni->buffer) - 1)
        ni->buffer[ni->buffer_idx++] = ch;
    else if (ch == '.' && ni->is_float &&
             ni->buffer_idx < (int)sizeof(ni->buffer) - 1 &&
             strchr(ni->buffer, '.') == NULL) {
        ni->buffer[ni->buffer_idx++] = ch;
    } else if (ch == KEY_UP || ch == KEY_DOWN) {
        /* Allow scrolling even in input mode */
        if (ch == KEY_UP)
            ui_state->log_scroll_offset++;
        else
            ui_state->log_scroll_offset--;

        if (ui_state->log_scroll_offset < 0)
            ui_state->log_scroll_offset = 0;
    }
}

static void ui_handle_fight(int ch, UiState *ui_state, Tavern *b, World *w)
{
    const char *race_str = race_name((enum Race)w->pending_event_race);
    char buf[160];

    /* NOTE: maybe i should refactor this? or ui.c in general because
       i don't want logic in ui.c */
    switch (ch) {
    case '1':
        if (b->money >= 50.0f) {
            b->money -= 50.0f;
            b->reputation -= 0.15f;
            b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
            tavern_snprintf(buf, sizeof(buf),
                            "You called the guard. The %s brawler was "
                            "removed. Cost: $50.",
                            race_str);
            log_message(&w->log, buf, LOG_INFO);
        } else {
            b->reputation -= 0.15;
            b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
            tavern_snprintf(buf, sizeof(buf),
                            "You called the guard on the %s brawler but "
                            "couldn't cover the fee. Rep took a hit.",
                            race_str);
            log_message(&w->log, buf, LOG_WARN);
        }
        ui_state->fight.resolved = 1;
        break;
    case '2':
        event_fight_break_up(b, w);
        ui_state->fight.resolved = 1;
        break;
    case '3':
        b->reputation -= 0.30f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        tavern_snprintf(buf, sizeof(buf),
                        "You ignored the %s brawl. Several customers left "
                        "in disgust.",
                        race_str);
        log_message(&w->log, buf, LOG_WARN);
        ui_state->fight.resolved = 1;
        break;
    }
}

static void ui_handle_vomit(int ch, UiState *ui_state, Tavern *b, World *w)
{
    const char *race_str = race_name((enum Race)w->pending_event_race);
    char buf[160];

    switch (ch) {
    case '1':
        b->handsomeness -= 0.20;
        b->reputation -= 0.30;
        b->rumor -= 0.30;
        ui_state->vomit.resolved = 1;
        break;
    case '2':
        b->money -= 500;
        b->reputation += 0.30;
        b->rumor += 0.30;
        ui_state->vomit.resolved = 1;
        break;
    case '3':
        b->reputation -= 0.30f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        tavern_snprintf(buf, sizeof(buf),
                        "You ignored the %s patron's mess. People are "
                        "disgusted.",
                        race_str);
        log_message(&w->log, buf, LOG_WARN);
        ui_state->vomit.resolved = 1;
        break;
    }
}

static void ui_handle_war(int ch, UiState *ui_state, Tavern *b, Kingdom *k,
                          World *w)
{
    if (ch < '1' || ch > '3')
        return;
    handle_war_declaration(ch - '0', b, k, w);
    ui_state->war.resolved = 1;
}

static void ui_handle_war_soldiers(int ch, UiState *ui_state, Tavern *b,
                                   const Kingdom *k, World *w)
{
    if (ch < '1' || ch > '3')
        return;
    handle_war_soldiers(ch - '0', b, k, w);
    ui_state->war_soldiers.resolved = 1;
}

static void ui_handle_war_refugees(int ch, UiState *ui_state, Tavern *b,
                                   Town *t, const Kingdom *k, World *w)
{
    if (ch < '1' || ch > '3')
        return;
    handle_war_refugees(ch - '0', b, t, k, w);
    ui_state->war_refugees.resolved = 1;
}

static void ui_handle_war_attack(int ch, UiState *ui_state, Tavern *b,
                                 const Kingdom *k, World *w)
{
    if (ch < '1' || ch > '2')
        return;
    handle_war_attack(ch - '0', b, k, w);
    ui_state->war_attack.resolved = 1;
}

static void ui_handle_steal(int ch, UiState *ui_state, Tavern *b, World *w)
{
    enum Race race = (enum Race)w->pending_event_race;
    switch (ch) {
    case '1':
        handle_steal(1, b, w, race);
        ui_state->steal.resolved = 1;
        break;
    case '2':
        handle_steal(2, b, w, race);
        ui_state->steal.resolved = 1;
        break;
    case '3':
        handle_steal(3, b, w, race);
        ui_state->steal.resolved = 1;
        break;
    }
}
static void ui_handle_cat_trouble(int ch, UiState *ui_state, Tavern *b,
                                  World *w)
{
    switch (ch) {
    case '1':
        b->reputation -= 0.05f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        log_message(&w->log, "You scooped up the cat and tossed it outside.",
                    LOG_INFO);
        ui_state->cat_trouble.resolved = 1;
        break;
    case '2':
        b->money -= 30.0f;
        b->reputation += 0.05f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        log_message(&w->log, "You paid someone to shoo the cat out and mop up.",
                    LOG_INFO);
        ui_state->cat_trouble.resolved = 1;
        break;
    case '3':
        b->reputation -= 0.20f;
        b->reputation = CLAMP(b->reputation, 0.0f, 1.0f);
        log_message(&w->log,
                    "You ignored the drunk cat. Patrons are not amused.",
                    LOG_WARN);
        ui_state->cat_trouble.resolved = 1;
        break;
    }
}

static void ui_handle_supplier(int ch, UiState *ui_state, Tavern *b, Town *t,
                               World *w)
{
    SupplierState *s = &ui_state->supplier;

    if (ch == 27) { /* ESC */
        ui_state->mode = UI_MODE_NORMAL;
    } else if (ch == KEY_UP) {
        if (s->selected > 0)
            s->selected--;
    } else if (ch == KEY_DOWN) {
        if (s->selected < t->merchant_count - 1)
            s->selected++;
    } else if (ch == '\n' || ch == '\r') {
        if (s->selected != b->supplier_id && s->selected >= 0 &&
            s->selected < t->merchant_count) {
            char buf[128];
            b->supplier_id = s->selected;
            b->supplier = &t->merchants[s->selected];
            tavern_snprintf(buf, sizeof(buf),
                            "Switched suppliers to merchant #%d.", s->selected);
            log_message(&w->log, buf, LOG_INFO);
        }
        ui_state->mode = UI_MODE_NORMAL;
    }
}

/* Handles the "which wine?" prompt that ACT_BUY_WINE and
   ACT_ADJUST_WINE_PRICE both go through before their usual number
   input, since which prompt/price applies depends on the variety. */
static void ui_handle_wine_variety(int ch, UiState *ui_state, Tavern *b,
                                   World *w)
{
    const char *wine_name;

    (void)b;
    (void)w;

    if (ch == 27) { /* ESC */
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    if (ch == 'a' || ch == 'A')
        ui_state->pending_wine = WINE_APPLE;
    else if (ch == 'g' || ch == 'G')
        ui_state->pending_wine = WINE_GRAPE;
    else
        return;

    wine_name = DRINK_NAMES[WINE_TO_DRINK(ui_state->pending_wine)];

    if (ui_state->pending_action == ACT_BUY_WINE) {
        tavern_snprintf(ui_state->wine_prompt_buf,
                        sizeof(ui_state->wine_prompt_buf),
                        "Buy how many glasses of %s? ", wine_name);
        ui_start_number_input(ui_state, ui_state->wine_prompt_buf, 1, 10000, 0);
    } else if (ui_state->pending_action == ACT_ADJUST_WINE_PRICE) {
        tavern_snprintf(ui_state->wine_prompt_buf,
                        sizeof(ui_state->wine_prompt_buf),
                        "New %s price (e.g. 125.00): ", wine_name);
        ui_start_number_input(ui_state, ui_state->wine_prompt_buf, 0.1f, 500.0f,
                              1);
    }
}

/* employee role selection modal handler */
static void ui_handle_hire_role(int ch, UiState *ui_state, Tavern *b,
                                Kingdom *k, World *w)
{
    Role role;
    const char *role_name;
    float base_wage;
    float cost;
    Employee *new_employees;
    uint32_t wage_cents;
    char buf[128];

    if (ch == 27) {
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    switch (ch) {
    case '1':
        role = ROLE_BARTENDER;
        role_name = "Bartender";
        base_wage = BASE_BARTENDER_WAGE;
        break;
    case '2':
        role = ROLE_WAITER;
        role_name = "Waiter";
        base_wage = BASE_WAITER_WAGE;
        break;
    case '3':
        role = ROLE_COOK;
        role_name = "Cook";
        base_wage = BASE_COOK_WAGE;
        break;
    case '4':
        role = ROLE_CLEANER;
        role_name = "Cleaner";
        base_wage = BASE_CLEANER_WAGE;
        break;
    default:
        return;
    }

    if (b->employee_count >= b->tavern_size * EMPLOYEES_PER_TAVERN_SIZE) {
        log_message(&w->log, "Tavern is already at maximum employee capacity.",
                    LOG_WARN);
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    cost = base_wage * k->inflation_rate;
    if (b->money < cost) {
        log_message(&w->log, "Cannot afford to hire an employee.", LOG_WARN);
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    new_employees = (Employee *)realloc(
        b->employees, sizeof(Employee) * (b->employee_count + 1));
    if (!new_employees) {
        log_message(&w->log, "Memory allocation failed for employee.",
                    LOG_ERROR);
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    b->employees = new_employees;
    b->money -= cost;

    wage_cents = (uint32_t)(cost * 100.0f);
    employee_init(&b->employees[b->employee_count],
                  (uint32_t)(b->employee_count + 1), role_name, role,
                  wage_cents);
    b->employee_count++;

    tavern_snprintf(buf, sizeof(buf), "Hired a new %s!", role_name);
    log_message(&w->log, buf, LOG_INFO);

    ui_state->mode = UI_MODE_NORMAL;
}

static void ui_handle_detail(int ch, UiState *ui_state, Tavern *b, World *w)
{
    Employee *emp;
    char msg[128];

    if (ch == 27) {
        ui_state->mode = UI_MODE_NORMAL;
        return;
    }

    if (b->employee_count <= 0)
        return;

    /* clamp cursor to bounds */
    if (ui_state->selected_employee >= b->employee_count)
        ui_state->selected_employee = b->employee_count - 1;
    if (ui_state->selected_employee < 0)
        ui_state->selected_employee = 0;

    if (ch == KEY_UP || ch == 'k' || ch == 'K') {
        if (ui_state->selected_employee > 0)
            ui_state->selected_employee--;
    } else if (ch == KEY_DOWN || ch == 'j' || ch == 'J') {
        if (ui_state->selected_employee < b->employee_count - 1)
            ui_state->selected_employee++;
    } else if (ch == '\n' || ch == '\r' || ch == ' ' || ch == 't' ||
               ch == 'T') {
        emp = &b->employees[ui_state->selected_employee];
        emp->on_duty = !emp->on_duty;
    } else if (ch == 'f' || ch == 'F') {
        emp = &b->employees[ui_state->selected_employee];
        tavern_snprintf(msg, sizeof(msg), "Fired employee #%u (%s).", emp->id,
                        ROLE_NAMES[emp->role]);
        employee_fire(b, emp);
        log_message(&w->log, msg, LOG_INFO);
        if (ui_state->selected_employee >= b->employee_count &&
            b->employee_count > 0)
            ui_state->selected_employee = b->employee_count - 1;
    } else if (ch >= '1' && ch <= '9') {
        int idx = ch - '1';
        if (idx < b->employee_count) {
            ui_state->selected_employee = idx;
            b->employees[idx].on_duty = !b->employees[idx].on_duty;
        }
    }
}

/* Updates UI state based on input, handling mode-specific logic. */
void ui_handle_input(int ch, UiState *ui_state, Tavern *b, Town *t, Kingdom *k,
                     World *w)
{
    int max_x, max_y;
    int max_scroll;

    getmaxyx(stdscr, max_y, max_x);
    (void)max_x;
    max_scroll = w->log.count - (get_log_height(max_y) - 1);
    if (max_scroll < 0)
        max_scroll = 0;

    if (ui_state->log_scroll_offset > max_scroll)
        ui_state->log_scroll_offset = max_scroll;

    if (ui_state->mode == UI_MODE_NUMBER_INPUT) {
        ui_handle_number_input(ch, ui_state, w);
    } else if (ui_state->mode == UI_MODE_FIGHT) {
        ui_handle_fight(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_VOMIT) {
        ui_handle_vomit(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_STEAL) {
        ui_handle_steal(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_CAT_TROUBLE) {
        ui_handle_cat_trouble(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_WAR) {
        ui_handle_war(ch, ui_state, b, k, w);
    } else if (ui_state->mode == UI_MODE_WAR_SOLDIERS) {
        ui_handle_war_soldiers(ch, ui_state, b, k, w);
    } else if (ui_state->mode == UI_MODE_WAR_REFUGEES) {
        ui_handle_war_refugees(ch, ui_state, b, t, k, w);
    } else if (ui_state->mode == UI_MODE_WAR_ATTACK) {
        ui_handle_war_attack(ch, ui_state, b, k, w);
    } else if (ui_state->mode == UI_MODE_SUPPLIER) {
        ui_handle_supplier(ch, ui_state, b, t, w);
    } else if (ui_state->mode == UI_MODE_WINE_VARIETY) {
        ui_handle_wine_variety(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_HIRE_ROLE) {
        ui_handle_hire_role(ch, ui_state, b, k, w);
    } else if (ui_state->mode == UI_MODE_DETAIL) {
        ui_handle_detail(ch, ui_state, b, w);
    } else if (ui_state->mode == UI_MODE_RELIGION) {
        if (ch == '1') {
            b->religion_id = 0;
            log_message(&w->log, "Tavern religion set to Earth.", LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == '2') {
            b->religion_id = 1;
            log_message(&w->log, "Tavern religion set to Sun.", LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == '3') {
            b->religion_id = 2;
            log_message(&w->log, "Tavern religion set to Rainbow.", LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == '4') {
            b->religion_id = 3;
            log_message(&w->log, "Tavern religion set to Moon.", LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == '5') {
            b->religion_id = 4;
            log_message(&w->log, "Tavern religion set to Discipline.",
                        LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == '0') {
            b->religion_id = -1;
            log_message(&w->log, "Tavern religion set to None.", LOG_INFO);
            ui_state->mode = UI_MODE_NORMAL;
        } else if (ch == 27 || ch == 'q' || ch == 'Q') {
            ui_state->mode = UI_MODE_NORMAL;
        }
    } else if (ui_state->mode == UI_MODE_COLLECT) {
        collect_handle_input(ch, &ui_state->collect, b);
    } else if (ui_state->mode == UI_MODE_NORMAL) {
        /* In normal mode, handle scrolling */
        if (ch == KEY_UP)
            ui_state->log_scroll_offset++;
        else if (ch == KEY_DOWN)
            ui_state->log_scroll_offset--;

        if (ui_state->log_scroll_offset < 0)
            ui_state->log_scroll_offset = 0;
    }
}

/* Actions that need a number/text input before they take effect.
   Single source of truth for whether an action needs input and what
   the prompt looks like. Adding an input-driven action means adding
   one row here, not a new branch in main.c's dispatch.
   ACT_BUY_WINE and ACT_ADJUST_WINE_PRICE aren't here - their prompt
   depends on which wine variety was picked first, so main.c routes
   them through UI_MODE_WINE_VARIETY instead, and their prompt text
   is built dynamically by ui_handle_wine_variety(). */
static const ActionInputSpec ACTION_INPUT_SPECS[] = {
    {ACT_ADVERTISE, "Advertise budget (1-10000): ", 1, 10000, 0},
    {ACT_ADJUST_ALE_PRICE, "New ale price (e.g. 3.50): ", 0.1f, 500.0f, 1},
    {ACT_BUY_ALE, "Buy how many mugs? ", 1, 10000, 0},
};

const ActionInputSpec *find_action_input_spec(Action a)
{
    size_t i;

    for (i = 0; i < sizeof(ACTION_INPUT_SPECS) / sizeof(ACTION_INPUT_SPECS[0]);
         i++) {
        if (ACTION_INPUT_SPECS[i].action == a)
            return &ACTION_INPUT_SPECS[i];
    }
    return NULL;
}

/* Explicit key -> action bindings. Order here has no relation to
   Action's enum order, so adding/reordering actions can't silently
   shift which key does what. */
static const struct {
    int key;
    Action action;
} ACTION_KEYS[] = {
    {'1', ACT_SKINCARE},
    {'2', ACT_CLEAN},
    {'3', ACT_TALK},
    {'4', ACT_CHECK_QUALITY},
    {'5', ACT_ADVERTISE},
    {'6', ACT_CLEAN_PATHWAY},
    {'7', ACT_BUY_ALE},
    {'8', ACT_BUY_WINE},
    {'w', ACT_ADJUST_ALE_PRICE},
    {'W', ACT_ADJUST_ALE_PRICE},
    {'e', ACT_ADJUST_WINE_PRICE},
    {'E', ACT_ADJUST_WINE_PRICE},
    {'9', ACT_COLLECT_FRUIT},
    {'M', ACT_MAKE_WINE},
    {'m', ACT_MAKE_WINE},
    {'P', ACT_HIRE_EMPLOYEES},
    {'p', ACT_HIRE_EMPLOYEES},
    {'X', ACT_EXPAND_TAVERN},
    {'x', ACT_EXPAND_TAVERN},
    {'B', ACT_WATER_BOWL_OUTSIDE},
    {'b', ACT_WATER_BOWL_OUTSIDE},
    {'R', ACT_SET_RELIGION},
    {'r', ACT_SET_RELIGION},
};

/* Convert a character to an action (only valid in NORMAL mode) */
Action read_action(int ch)
{
    size_t i;

    if (ch == 'q' || ch == 'Q')
        return (Action)-1; /* Signal to quit */

    for (i = 0; i < sizeof(ACTION_KEYS) / sizeof(ACTION_KEYS[0]); i++) {
        if (ACTION_KEYS[i].key == ch)
            return ACTION_KEYS[i].action;
    }

    return (Action)-2; /* Invalid input */
}

/* Process a confirmed action with its parameter */
void ui_process_action(UiState *ui_state, Tavern *b, Town *t, Kingdom *k,
                       World *w)
{
    int input_value;
    int was_cancelled;

    if (ui_state->number_input.is_confirmed == 0)
        return;

    input_value = ui_state->number_input.result;
    was_cancelled = (ui_state->number_input.is_confirmed == -1);

    if (!was_cancelled) {
        switch (ui_state->pending_action) {
        case ACT_ADJUST_ALE_PRICE: {
            float fval = ui_state->number_input.float_result;
            char buf[128];

            b->drinks[DRINK_ALE].price = CLAMP(fval, 0.1f, 500.0f);
            tavern_snprintf(buf, sizeof(buf), "Price adjusted to $%.2f",
                            b->drinks[DRINK_ALE].price);
            log_message(&w->log, buf, LOG_INFO);
            break;
        }
        case ACT_ADJUST_WINE_PRICE: {
            DrinkType dt = WINE_TO_DRINK(ui_state->pending_wine);
            float fval = ui_state->number_input.float_result;
            char buf[128];

            b->drinks[dt].price = CLAMP(fval, 0.1f, 500.0f);
            tavern_snprintf(buf, sizeof(buf), "%s price adjusted to $%.2f",
                            DRINK_NAMES[dt], b->drinks[dt].price);
            log_message(&w->log, buf, LOG_INFO);
            break;
        }
        case ACT_ADVERTISE: {
            char buf[128];

            apply_action(b, ACT_ADVERTISE, t, k, w, input_value);
            tavern_snprintf(buf, sizeof(buf), "Advertised with budget $%d",
                            input_value);
            log_message(&w->log, buf, LOG_INFO);
            break;
        }

        case ACT_BUY_ALE: {
            int in_stock = merchant_available_stock(b->supplier, DRINK_ALE);
            float unit_price = merchant_quote_price(b->supplier, b, DRINK_ALE);
            int want = input_value < in_stock ? input_value : in_stock;
            float cost;

            if (want <= 0) {
                log_message(&w->log, "The merchant is out of ale today.",
                            LOG_INFO);
                break;
            }

            cost = want * unit_price;

            if (b->money < cost) {
                int affordable = (int)(b->money / unit_price);
                if (affordable > want)
                    affordable = want;
                if (affordable <= 0)
                    log_message(&w->log, "Cannot afford any ale.", LOG_INFO);
                else {
                    char buf[128];

                    b->money -= affordable * unit_price;
                    b->drinks[DRINK_ALE].inventory.amount += affordable;
                    tavern_recompute_total_inventory(b);
                    merchant_record_purchase(b->supplier, b->id, DRINK_ALE,
                                             affordable);

                    tavern_snprintf(buf, sizeof(buf), "Bought %d mugs",
                                    affordable);
                    log_message(&w->log, buf, LOG_INFO);
                }
            } else {
                char buf[128];

                b->money -= cost;
                b->drinks[DRINK_ALE].inventory.amount += want;
                tavern_recompute_total_inventory(b);
                merchant_record_purchase(b->supplier, b->id, DRINK_ALE, want);

                tavern_snprintf(buf, sizeof(buf), "Bought %d mugs for $%.2f",
                                want, cost);
                log_message(&w->log, buf, LOG_INFO);
            }
            break;
        }

        case ACT_BUY_WINE: {
            DrinkType dt = WINE_TO_DRINK(ui_state->pending_wine);
            const char *name = DRINK_NAMES[dt];
            int in_stock = merchant_available_stock(b->supplier, dt);
            float unit_price = merchant_quote_price(b->supplier, b, dt);
            int want = input_value < in_stock ? input_value : in_stock;
            float cost;

            if (want <= 0) {
                char buf[128];
                tavern_snprintf(buf, sizeof(buf),
                                "The merchant is out of %s today.", name);
                log_message(&w->log, buf, LOG_INFO);
                break;
            }

            cost = want * unit_price;

            if (b->money < cost) {
                int affordable = (int)(b->money / unit_price);
                if (affordable > want)
                    affordable = want;
                if (affordable <= 0) {
                    char buf[128];
                    tavern_snprintf(buf, sizeof(buf), "Cannot afford any %s.",
                                    name);
                    log_message(&w->log, buf, LOG_INFO);
                } else {
                    char buf[128];

                    b->money -= affordable * unit_price;
                    b->drinks[dt].inventory.amount += affordable;
                    tavern_recompute_total_inventory(b);
                    merchant_record_purchase(b->supplier, b->id, dt,
                                             affordable);

                    tavern_snprintf(buf, sizeof(buf), "Bought %d glasses of %s",
                                    affordable, name);
                    log_message(&w->log, buf, LOG_INFO);
                }
            } else {
                char buf[128];

                b->money -= cost;
                b->drinks[dt].inventory.amount += want;
                tavern_recompute_total_inventory(b);
                merchant_record_purchase(b->supplier, b->id, dt, want);

                tavern_snprintf(buf, sizeof(buf),
                                "Bought %d glasses of %s for $%.2f", want, name,
                                cost);
                log_message(&w->log, buf, LOG_INFO);
            }
            break;
        }

        default:
            break;
        }
    } else {
        switch (ui_state->pending_action) {
        case ACT_ADJUST_ALE_PRICE:
            log_message(&w->log, "Price adjustment cancelled.", LOG_INFO);
            break;
        case ACT_ADJUST_WINE_PRICE:
            log_message(&w->log, "Price adjustment cancelled.", LOG_INFO);
            break;
        case ACT_ADVERTISE:
            log_message(&w->log, "Advertising cancelled.", LOG_INFO);
            break;
        case ACT_BUY_ALE:
            log_message(&w->log, "Stock purchase cancelled.", LOG_INFO);
            break;
        case ACT_BUY_WINE:
            log_message(&w->log, "Stock purchase cancelled.", LOG_INFO);
            break;
        default:
            break;
        }
    }

    ui_state->number_input.is_confirmed = 0;
    ui_state->pending_action = (Action)0;
}
