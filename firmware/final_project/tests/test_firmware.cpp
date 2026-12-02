#include "button.h"
#include "config.h"
#include "force.h"
#include "game.h"
#include <Arduino.h>
#include "hall.h"
#include "imu.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static unsigned groups;
#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static void run(void (*test)(void), const char *name)
{
    test();
    ++groups;
    printf("PASS %s\n", name);
}

static uint32_t seed_for(action_t action)
{
    switch (action) {
        case ACTION_CHARGE: return 0;
        case ACTION_LEARN: return 1;
        case ACTION_CAST: return 2;
        default: CHECK(false); return 0;
    }
}

static void begin_round(game_t *game, page_t page, action_t action, uint32_t now)
{
    game_init(game);
    CHECK(game_start(game, page, now, seed_for(action)));
    CHECK(game->state == GAME_PROMPT);
    CHECK(game->score == 0);
    CHECK(game->action == action);
    CHECK(game_remaining_ms(game, now) == 0);
    game_prompt_started(game, now);
    CHECK(game->state == GAME_WAIT_ACTION);
    CHECK(game_remaining_ms(game, now) == GAME_INITIAL_WINDOW_MS);
}

static void test_hall_truth_table(void)
{
    const page_t expected[] = {PAGE_3, PAGE_INVALID, PAGE_2, PAGE_1};
    for (unsigned pair = 0; pair < 4; ++pair) {
        hall_t hall;
        hall_init(&hall, 100);
        const uint16_t first = (uint16_t)(HALL1_BASELINE_ADC +
            ((pair & 2u) ? HALL_DETECT_DELTA_ADC : 0u));
        /* Use the other magnetic pole on sensor 2 to verify absolute delta. */
        const uint16_t second = (uint16_t)(HALL2_BASELINE_ADC -
            ((pair & 1u) ? HALL_DETECT_DELTA_ADC : 0u));
        CHECK(hall_update(&hall, first, second, 100) == PAGE_INVALID);
        CHECK(hall_update(&hall, first, second, 100 + HALL_STABLE_MS - 1) == PAGE_INVALID);
        CHECK(hall_update(&hall, first, second, 100 + HALL_STABLE_MS) == expected[pair]);
    }
}

static void test_hall_noise_and_hysteresis(void)
{
    hall_t hall;
    const uint16_t off1 = HALL1_BASELINE_ADC;
    const uint16_t off2 = HALL2_BASELINE_ADC;
    const uint16_t on1 = HALL1_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    const uint16_t on2 = HALL2_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    const uint16_t middle = HALL1_BASELINE_ADC +
        (HALL_RELEASE_DELTA_ADC + HALL_DETECT_DELTA_ADC) / 2;
    hall_init(&hall, 0);
    CHECK(hall_update(&hall, on1, on2, 0) == PAGE_INVALID);
    CHECK(hall_update(&hall, on1, on2, HALL_STABLE_MS) == PAGE_1);
    CHECK(hall_update(&hall, on1, off2, 100) == PAGE_1);
    CHECK(hall_update(&hall, on1, on2, 120) == PAGE_1);
    CHECK(hall_update(&hall, on1, off2, 150) == PAGE_1);
    CHECK(hall_update(&hall, on1, off2, 150 + HALL_STABLE_MS - 1) == PAGE_1);
    CHECK(hall_update(&hall, on1, off2, 150 + HALL_STABLE_MS) == PAGE_2);
    CHECK(hall_update(&hall, middle, off2, 500) == PAGE_2);
    CHECK(hall_update(&hall, middle, off2, 600) == PAGE_2);
    CHECK(hall_update(&hall, off1, off2, 700) == PAGE_2);
    CHECK(hall_update(&hall, off1, off2, 700 + HALL_STABLE_MS) == PAGE_3);
    CHECK(hall_update(&hall, middle, off2, 900) == PAGE_3);
    CHECK(hall_update(&hall, middle, off2, 1000) == PAGE_3);
    CHECK(hall_update(&hall, off1, on2, 1100) == PAGE_3);
    CHECK(hall_update(&hall, off1, on2, 1100 + HALL_STABLE_MS) == PAGE_INVALID);
}

static void test_all_learn_transitions(void)
{
    for (page_t from = PAGE_1; from <= PAGE_3; from = (page_t)(from + 1)) {
        for (page_t to = PAGE_1; to <= PAGE_3; to = (page_t)(to + 1)) {
            if (from == to) continue;
            game_t game;
            begin_round(&game, from, ACTION_LEARN, 0);
            game_update(&game, 100, to, ACTION_NONE, true, 0);
            CHECK(game.state == GAME_SUCCESS);
            CHECK(game.score == 1);
            game_update(&game, 101, to, ACTION_NONE, true, 0);
            CHECK(game.score == 1);
        }
    }
}

static void test_learn_requires_valid_page_change(void)
{
    game_t game;
    begin_round(&game, PAGE_2, ACTION_LEARN, 0);
    game_update(&game, 50, PAGE_2, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 0);
    game_update(&game, 100, PAGE_INVALID, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 0);
    game_update(&game, 100 + GAME_INVALID_PAGE_MS - 1, PAGE_INVALID, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 0);
    game_update(&game, 100 + GAME_INVALID_PAGE_MS, PAGE_INVALID, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_PAGE && game.score == 0);

    begin_round(&game, PAGE_2, ACTION_LEARN, 0);
    game_update(&game, 100, PAGE_INVALID, ACTION_NONE, true, 0);
    game_update(&game, 110, PAGE_3, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_SUCCESS && game.score == 1);

    game_init(&game);
    CHECK(!game_start(&game, PAGE_INVALID, 0, 0));
    CHECK(game.state == GAME_IDLE);
}

static void test_first_wrong_action_ends_game(void)
{
    const action_t actions[] = {ACTION_CHARGE, ACTION_LEARN, ACTION_CAST};
    for (unsigned required = 0; required < 3; ++required) {
        for (unsigned actual = 0; actual < 3; ++actual) {
            if (required == actual) continue;
            game_t game;
            begin_round(&game, PAGE_1, actions[required], 0);
            const page_t page = actions[actual] == ACTION_LEARN ? PAGE_2 : PAGE_1;
            const uint8_t events = actions[actual] == ACTION_LEARN ? ACTION_NONE : actions[actual];
            game_update(&game, 100, page, events, true, 0);
            CHECK(game.state == GAME_OVER);
            CHECK(game.failure == FAILURE_WRONG_ACTION && game.score == 0);
            game_update(&game, 101, PAGE_2, actions[required], true, 0);
            CHECK(game.state == GAME_OVER && game.score == 0);
        }
    }
    game_t game;
    begin_round(&game, PAGE_1, ACTION_CHARGE, 0);
    game_update(&game, 100, PAGE_1, ACTION_CHARGE | ACTION_CAST, true, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_WRONG_ACTION);
}

static void test_deadline_and_hardware_failure(void)
{
    game_t game;
    begin_round(&game, PAGE_1, ACTION_CAST, 100);
    game_update(&game, 100 + GAME_INITIAL_WINDOW_MS - 1, PAGE_1, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_WAIT_ACTION);
    CHECK(game_remaining_ms(&game, 100 + GAME_INITIAL_WINDOW_MS - 1) == 1);
    CHECK(game_remaining_ms(&game, 100 + GAME_INITIAL_WINDOW_MS) == 0);
    game_update(&game, 100 + GAME_INITIAL_WINDOW_MS, PAGE_1, ACTION_CAST, true, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_TIMEOUT && game.score == 0);

    begin_round(&game, PAGE_1, ACTION_CAST, 0);
    game_update(&game, GAME_INITIAL_WINDOW_MS - 1, PAGE_1, ACTION_CAST, true, 0);
    CHECK(game.state == GAME_SUCCESS && game.score == 1);

    begin_round(&game, PAGE_1, ACTION_CHARGE, 0);
    game_update(&game, 10, PAGE_1, ACTION_CHARGE, false, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_HARDWARE && game.score == 0);
}

static void test_scoring_speed_cap_and_restart(void)
{
    game_t game;
    uint32_t now = 0;
    uint32_t expected_window = GAME_INITIAL_WINDOW_MS;
    const uint32_t rounds_to_floor =
        (GAME_INITIAL_WINDOW_MS - GAME_MIN_WINDOW_MS + GAME_WINDOW_STEP_MS - 1u) /
        GAME_WINDOW_STEP_MS;
    // Exercise several rounds at the floor and keep checking scores beyond 99.
    const uint32_t target_score = rounds_to_floor + 5u > 100u ? rounds_to_floor + 5u : 100u;
    begin_round(&game, PAGE_1, ACTION_CHARGE, now);
    for (uint32_t score = 1; score <= target_score; ++score) {
        now += 10;
        game_update(&game, now, PAGE_1, ACTION_CHARGE, true, 0);
        const uint32_t next = expected_window > GAME_WINDOW_STEP_MS ?
            expected_window - GAME_WINDOW_STEP_MS : 0;
        expected_window = next > GAME_MIN_WINDOW_MS ? next : GAME_MIN_WINDOW_MS;
        CHECK(game.state == GAME_SUCCESS);
        CHECK(game.score == score);
        CHECK(game.window_ms == expected_window);
        now += GAME_SUCCESS_MS;
        game_update(&game, now, PAGE_1, ACTION_NONE, true, 0);
        CHECK(game.state == GAME_PROMPT);
        game_prompt_started(&game, now);
    }
    CHECK(game.window_ms == GAME_MIN_WINDOW_MS);
    CHECK(!game_start(&game, PAGE_1, now, 0));
    game_update(&game, now + 1, PAGE_1, ACTION_CAST, true, 0);
    CHECK(game.state == GAME_OVER && game.score == target_score);
    game_update(&game, now + 2, PAGE_1, ACTION_CHARGE, true, 0);
    CHECK(game.state == GAME_OVER && game.score == target_score);
    CHECK(game_start(&game, PAGE_3, now + 3, seed_for(ACTION_LEARN)));
    CHECK(game.state == GAME_PROMPT && game.score == 0);
    CHECK(game.window_ms == GAME_INITIAL_WINDOW_MS && game.failure == FAILURE_NONE);
    CHECK(game.prompt_page == PAGE_3);
}

static void test_async_receipt_deadlines(void)
{
    game_t game;
    const uint32_t start = 100;
    const uint32_t deadline = start + GAME_INITIAL_WINDOW_MS;
    const uint32_t processed = deadline + 50;
    begin_round(&game, PAGE_1, ACTION_CHARGE, start);
    game_receive_action(&game, deadline - 1, processed, PAGE_1, ACTION_CHARGE);
    CHECK(game.state == GAME_SUCCESS && game.score == 1);
    CHECK(game.state_started_ms == processed);
    game_receive_action(&game, deadline - 1, processed + 1, PAGE_1, ACTION_CHARGE);
    CHECK(game.score == 1);
    game_update(&game, processed + GAME_SUCCESS_MS - 1, PAGE_1, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_SUCCESS);
    game_update(&game, processed + GAME_SUCCESS_MS, PAGE_1, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_PROMPT);

    begin_round(&game, PAGE_1, ACTION_CHARGE, start);
    game_receive_action(&game, deadline, processed, PAGE_1, ACTION_CHARGE);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 0);
    game_update(&game, processed, PAGE_1, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_TIMEOUT);

    begin_round(&game, PAGE_1, ACTION_CHARGE, start);
    game_receive_action(&game, start - 1, start + 10, PAGE_1, ACTION_CHARGE);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 0);
    game_receive_action(&game, deadline - 1, processed, PAGE_1, ACTION_CAST);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_WRONG_ACTION);

    const uint32_t near_wrap = UINT32_MAX - 20u;
    begin_round(&game, PAGE_1, ACTION_CAST, near_wrap);
    game_receive_action(&game, near_wrap + GAME_INITIAL_WINDOW_MS - 1,
                        near_wrap + GAME_INITIAL_WINDOW_MS + 20, PAGE_1, ACTION_CAST);
    CHECK(game.state == GAME_SUCCESS && game.score == 1);
}

static void test_feedback_phase_discards_input(void)
{
    game_t game;
    begin_round(&game, PAGE_1, ACTION_CHARGE, 0);
    game_update(&game, 10, PAGE_1, ACTION_CHARGE, true, 0);
    CHECK(game.state == GAME_SUCCESS && game.score == 1);
    game_update(&game, 11, PAGE_2, ACTION_CAST, true, seed_for(ACTION_CHARGE));
    CHECK(game.state == GAME_SUCCESS && game.score == 1);
    game_update(&game, 10 + GAME_SUCCESS_MS, PAGE_2, ACTION_CAST, true, seed_for(ACTION_CHARGE));
    CHECK(game.state == GAME_PROMPT && game.score == 1);
    game_prompt_started(&game, 10 + GAME_SUCCESS_MS);
    game_update(&game, 11 + GAME_SUCCESS_MS, PAGE_2, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_WAIT_ACTION && game.score == 1);
    game_update(&game, 12 + GAME_SUCCESS_MS, PAGE_2, ACTION_CHARGE, true, 0);
    CHECK(game.state == GAME_SUCCESS && game.score == 2);
}

static void test_force_release_and_debounce(void)
{
    force_t force;
    const uint16_t high = FORCE_PRESS_ADC;
    const uint16_t low = FORCE_RELEASE_ADC;
    const uint16_t middle = (FORCE_PRESS_ADC + FORCE_RELEASE_ADC) / 2;
    force_init(&force);
    CHECK(!force_update(&force, high, 0));
    CHECK(!force_update(&force, high, 1000));
    CHECK(!force_update(&force, low, 1010));
    CHECK(!force_update(&force, low, 1010 + FORCE_STABLE_MS));
    CHECK(!force_update(&force, high, 1100));
    CHECK(!force_update(&force, high, 1100 + FORCE_STABLE_MS - 1));
    CHECK(force_update(&force, high, 1100 + FORCE_STABLE_MS));
    CHECK(!force_update(&force, high, 1200));
    CHECK(!force_update(&force, middle, 1300));
    CHECK(!force_update(&force, middle, 1400));
    CHECK(!force_update(&force, high, 1500));
    CHECK(!force_update(&force, low, 1600));
    CHECK(!force_update(&force, high, 1600 + FORCE_STABLE_MS - 1));
    CHECK(!force_update(&force, high, 1700));
    CHECK(!force_update(&force, low, 1800));
    CHECK(!force_update(&force, low, 1800 + FORCE_STABLE_MS));
    CHECK(!force_update(&force, high, 1900));
    CHECK(!force_update(&force, low, 1900 + FORCE_STABLE_MS - 1));
    CHECK(!force_update(&force, high, 2000));
    CHECK(force_update(&force, high, 2000 + FORCE_STABLE_MS));
    CHECK(!force_update(&force, high, 3000));
}

static void test_button_release_and_debounce(void)
{
    button_t button;
    button_init(&button);
    CHECK(!button_update(&button, true, 0));
    CHECK(!button_update(&button, true, 1000));
    CHECK(!button_update(&button, false, 1010));
    CHECK(!button_update(&button, false, 1010 + BUTTON_STABLE_MS));
    CHECK(!button_update(&button, true, 1100));
    CHECK(!button_update(&button, true, 1100 + BUTTON_STABLE_MS - 1));
    CHECK(button_update(&button, true, 1100 + BUTTON_STABLE_MS));
    CHECK(!button_update(&button, true, 1200));
    CHECK(!button_update(&button, false, 1300));
    CHECK(!button_update(&button, true, 1300 + BUTTON_STABLE_MS - 1));
    CHECK(!button_update(&button, true, 1400));
    CHECK(!button_update(&button, false, 1500));
    CHECK(!button_update(&button, false, 1500 + BUTTON_STABLE_MS));
    CHECK(!button_update(&button, true, 1600));
    CHECK(button_update(&button, true, 1600 + BUTTON_STABLE_MS));
    CHECK(!button_update(&button, true, 1700));
}

static void test_imu_neutral_rearm_and_bad_samples(void)
{
    imu_t imu;
    const float fast = CAST_TRIGGER_RAD_S + 0.5f;
    imu_init(&imu);
    CHECK(!imu_update(&imu, fast, 0, 0, 0));
    CHECK(!imu_update(&imu, 0, 0, 0, 10));
    CHECK(!imu_update(&imu, 0, 0, 0, 10 + CAST_NEUTRAL_MS - 1));
    CHECK(!imu_update(&imu, 0, fast, 0, 10 + CAST_NEUTRAL_MS));
    CHECK(!imu_update(&imu, 0, 0, 0, 200));
    CHECK(!imu_update(&imu, 0, 0, 0, 200 + CAST_NEUTRAL_MS));
    CHECK(!imu_update(&imu, CAST_TRIGGER_RAD_S, 0, 0, 400));
    CHECK(imu_update(&imu, 0, 0, -fast, 401));
    CHECK(!imu_update(&imu, 0, 0, -fast, 402));
    CHECK(!imu_update(&imu, 0, 0, 0, 500));
    CHECK(!imu_update(&imu, CAST_RELEASE_RAD_S + 0.1f, 0, 0, 550));
    CHECK(!imu_update(&imu, 0, 0, 0, 600));
    CHECK(!imu_update(&imu, 0, 0, 0, 600 + CAST_NEUTRAL_MS));
    CHECK(imu_update(&imu, fast, 0, 0, 800));
    CHECK(!imu_update(&imu, NAN, 0, 0, 801));
    CHECK(!imu_update(&imu, INFINITY, 0, 0, 802));
    CHECK(!imu_update(&imu, FLT_MAX, FLT_MAX, FLT_MAX, 803));
    CHECK(!imu_update(&imu, fast, 0, 0, 804));
    CHECK(!imu_update(&imu, 0, 0, 0, 900));
    CHECK(!imu_update(&imu, 0, 0, 0, 900 + CAST_NEUTRAL_MS));
    CHECK(imu_update(&imu, -fast, 0, 0, 1100));
}

static void test_millis_rollover(void)
{
    const uint32_t near_wrap = UINT32_MAX - 20u;
    hall_t hall;
    hall_init(&hall, near_wrap);
    CHECK(hall_update(&hall, HALL1_BASELINE_ADC, HALL2_BASELINE_ADC, near_wrap) == PAGE_INVALID);
    CHECK(hall_update(&hall, HALL1_BASELINE_ADC, HALL2_BASELINE_ADC,
                      near_wrap + HALL_STABLE_MS) == PAGE_3);
    force_t force;
    force_init(&force);
    CHECK(!force_update(&force, 0, near_wrap));
    CHECK(!force_update(&force, 0, near_wrap + FORCE_STABLE_MS));
    CHECK(!force_update(&force, FORCE_PRESS_ADC, near_wrap + FORCE_STABLE_MS + 1));
    CHECK(force_update(&force, FORCE_PRESS_ADC, near_wrap + 2 * FORCE_STABLE_MS + 1));
    button_t button;
    button_init(&button);
    CHECK(!button_update(&button, false, near_wrap));
    CHECK(!button_update(&button, false, near_wrap + BUTTON_STABLE_MS));
    CHECK(!button_update(&button, true, near_wrap + BUTTON_STABLE_MS + 1));
    CHECK(button_update(&button, true, near_wrap + 2 * BUTTON_STABLE_MS + 1));
    imu_t imu;
    imu_init(&imu);
    CHECK(!imu_update(&imu, 0, 0, 0, near_wrap));
    CHECK(!imu_update(&imu, 0, 0, 0, near_wrap + CAST_NEUTRAL_MS));
    CHECK(imu_update(&imu, CAST_TRIGGER_RAD_S + 1, 0, 0, near_wrap + CAST_NEUTRAL_MS + 1));
    game_t game;
    begin_round(&game, PAGE_1, ACTION_CHARGE, near_wrap);
    CHECK(game_remaining_ms(&game, near_wrap + GAME_INITIAL_WINDOW_MS - 1) == 1);
    game_update(&game, near_wrap + GAME_INITIAL_WINDOW_MS, PAGE_1, ACTION_NONE, true, 0);
    CHECK(game.state == GAME_OVER && game.failure == FAILURE_TIMEOUT);
}

int main(void)
{
    run(test_hall_truth_table, "Hall truth table and startup settling");
    run(test_hall_noise_and_hysteresis, "Hall bounce and hysteresis");
    run(test_all_learn_transitions, "All six valid Learn It transitions");
    run(test_learn_requires_valid_page_change, "Learn It requires a valid page change");
    run(test_first_wrong_action_ends_game, "First incorrect or simultaneous action loses");
    run(test_deadline_and_hardware_failure, "Deadline boundaries and hardware loss");
    run(test_async_receipt_deadlines, "On-time wireless receipt survives delayed processing");
    run(test_scoring_speed_cap_and_restart, "Scoring beyond 99, speed floor, one life and restart");
    run(test_feedback_phase_discards_input, "Feedback-period input does not leak to next round");
    run(test_force_release_and_debounce, "Squeeze debounce, held input and fresh release");
    run(test_button_release_and_debounce, "Button debounce and held-at-boot suppression");
    run(test_imu_neutral_rearm_and_bad_samples, "Cast neutral rearm and invalid IMU samples");
    run(test_millis_rollover, "Sensor and game timing across millis rollover");
    printf("\n%u test groups passed (%u checks).\n", groups, checks);
    return EXIT_SUCCESS;
}

