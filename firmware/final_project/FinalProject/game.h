#ifndef BOPIT_GAME_H
#define BOPIT_GAME_H
#include <stdint.h>

enum page_t { PAGE_INVALID = 0, PAGE_1 = 1, PAGE_2 = 2, PAGE_3 = 3 };
enum action_t { ACTION_NONE = 0, ACTION_CHARGE = 1, ACTION_LEARN = 2, ACTION_CAST = 4 };
enum game_state_t { GAME_IDLE, GAME_PROMPT, GAME_WAIT_ACTION, GAME_SUCCESS, GAME_OVER };
enum failure_t { FAILURE_NONE, FAILURE_WRONG_ACTION, FAILURE_TIMEOUT, FAILURE_PAGE, FAILURE_HARDWARE };
struct game_t {
    game_state_t state;
    action_t action;
    failure_t failure;
    uint32_t score;
    uint32_t window_ms;
    uint32_t state_started_ms;
    uint32_t round_id;
    uint32_t invalid_since_ms;
    page_t prompt_page;
    bool invalid_pending;
};

void game_init(game_t *game);
bool game_start(game_t *game, page_t page, uint32_t now, uint32_t random_value);
/* Called only after the audio command is queued. Starts this round's deadline. */
void game_prompt_started(game_t *game, uint32_t now);
/* Asynchronous input: judge the receipt time, start feedback at processing time. */
void game_receive_action(game_t *game, uint32_t received_ms, uint32_t now,
                         page_t page, uint8_t events);
/* Events are rising edges; page changes are derived here from the prompt page. */
void game_update(game_t *game, uint32_t now, page_t page, uint8_t events,
                 bool hardware_ready, uint32_t random_value);
void game_fail(game_t *game, failure_t reason, uint32_t now);
uint32_t game_remaining_ms(const game_t *game, uint32_t now);
const char *game_action_name(action_t action);
const char *game_failure_name(failure_t failure);

#endif
