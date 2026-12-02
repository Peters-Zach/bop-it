#include "game.h"
#include "config.h"
#include <limits.h>

static bool valid_page(page_t page) {
    return page >= PAGE_1 && page <= PAGE_3;
}

static void next_prompt(game_t *game, page_t page, uint32_t now, uint32_t random_value) {
    /* Every round chooses one of the three actions; repeats are allowed. */
    static const action_t actions[] = {ACTION_CHARGE, ACTION_LEARN, ACTION_CAST};
    game->action = actions[random_value % 3u];
    game->prompt_page = page;
    game->state = GAME_PROMPT;
    game->state_started_ms = now;
    game->invalid_pending = false;
    ++game->round_id;
}

void game_init(game_t *game) {
    *game = {};
    game->state = GAME_IDLE;
    game->window_ms = GAME_INITIAL_WINDOW_MS;
}

bool game_start(game_t *game, page_t page, uint32_t now, uint32_t random_value) {
    if ((game->state != GAME_IDLE && game->state != GAME_OVER) || !valid_page(page)) {
        return false;
    }
    game_init(game);
    next_prompt(game, page, now, random_value);
    return true;
}

void game_prompt_started(game_t *game, uint32_t now) {
    if (game->state == GAME_PROMPT) {
        game->state = GAME_WAIT_ACTION;
        game->state_started_ms = now;
    }
}

void game_fail(game_t *game, failure_t reason, uint32_t now) {
    if (game->state == GAME_IDLE || game->state == GAME_OVER) return;
    game->state = GAME_OVER;
    game->failure = reason;
    game->state_started_ms = now;
}

void game_receive_action(game_t *game, uint32_t received_ms, uint32_t now,
                         page_t page, uint8_t events) {
    if (game->state != GAME_WAIT_ACTION ||
        (uint32_t)(received_ms - game->state_started_ms) >= game->window_ms) return;
    if (valid_page(page) && page != game->prompt_page) events |= ACTION_LEARN;
    if (events == ACTION_NONE) return;
    if (events != (uint8_t)game->action) {
        game_fail(game, FAILURE_WRONG_ACTION, now);
        return;
    }
    if (!valid_page(page)) return;
    /* One correct action earns one point and makes the next round faster. */
    if (game->score < UINT32_MAX) ++game->score;
    const uint32_t room = game->window_ms - GAME_MIN_WINDOW_MS;
    game->window_ms -= room < GAME_WINDOW_STEP_MS ? room : GAME_WINDOW_STEP_MS;
    game->state = GAME_SUCCESS;
    game->state_started_ms = now;
}

void game_update(game_t *game, uint32_t now, page_t page, uint8_t events,
                 bool hardware_ready, uint32_t random_value) {
    if (game->state == GAME_IDLE || game->state == GAME_OVER) return;
    if (!hardware_ready) {
        game_fail(game, FAILURE_HARDWARE, now);
        return;
    }

    /* Transitions can briefly produce H1=0/H2=1. Never score that as a page. */
    if (!valid_page(page)) {
        if (!game->invalid_pending) {
            game->invalid_pending = true;
            game->invalid_since_ms = now;
        } else if ((uint32_t)(now - game->invalid_since_ms) >= GAME_INVALID_PAGE_MS) {
            game_fail(game, FAILURE_PAGE, now);
            return;
        }
    } else {
        game->invalid_pending = false;
    }

    if (game->state == GAME_SUCCESS) {
        if ((uint32_t)(now - game->state_started_ms) >= GAME_SUCCESS_MS && valid_page(page)) {
            next_prompt(game, page, now, random_value);
        }
        return;
    }
    if (game->state != GAME_WAIT_ACTION) return;

    /* At the deadline the round is over, even if an input arrives in this tick. */
    if ((uint32_t)(now - game->state_started_ms) >= game->window_ms) {
        game_fail(game, FAILURE_TIMEOUT, now);
        return;
    }
    /* Multiple simultaneous actions also fail: the player must do the prompt. */
    game_receive_action(game, now, now, page, events);
}

uint32_t game_remaining_ms(const game_t *game, uint32_t now) {
    if (game->state != GAME_WAIT_ACTION) return 0;
    const uint32_t elapsed = (uint32_t)(now - game->state_started_ms);
    return elapsed >= game->window_ms ? 0 : game->window_ms - elapsed;
}

const char *game_action_name(action_t action) {
    switch (action) {
        case ACTION_CHARGE: return "Charge It";
        case ACTION_LEARN: return "Learn It";
        case ACTION_CAST: return "Cast It";
        default: return "Ready";
    }
}

const char *game_failure_name(failure_t failure) {
    switch (failure) {
        case FAILURE_WRONG_ACTION: return "Wrong action";
        case FAILURE_TIMEOUT: return "Time ran out";
        case FAILURE_PAGE: return "Check Hall sensors";
        case FAILURE_HARDWARE: return "Check audio / wand";
        default: return "";
    }
}
