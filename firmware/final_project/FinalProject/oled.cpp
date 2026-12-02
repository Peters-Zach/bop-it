#include "oled.h"
#include "config.h"

#if !BOPIT_ROLE_WAND
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <stdio.h>
#include <string.h>

#if BOPIT_USE_SH1106
#include <Adafruit_SH110X.h>
static Adafruit_SH1106G display(128, 64, &SPI, BOOK_OLED_DC_PIN,
                               BOOK_OLED_RESET_PIN, BOOK_OLED_CS_PIN, 1000000);
#else
#include <Adafruit_SSD1306.h>
static Adafruit_SSD1306 display(128, 64, &SPI, BOOK_OLED_DC_PIN,
                               BOOK_OLED_RESET_PIN, BOOK_OLED_CS_PIN, 1000000);
#endif

static bool ready;
static bool first_frame;
static uint32_t last_frame_ms;
static game_state_t previous_state;
static uint32_t previous_score;
static page_t last_confirmed_page;

bool oled_init() {
    ready = false;
    first_frame = true;
    last_confirmed_page = PAGE_INVALID;
    if (!SPI.begin(BOOK_OLED_SCK_PIN, -1, BOOK_OLED_MOSI_PIN, BOOK_OLED_CS_PIN)) return false;
#if BOPIT_USE_SH1106
    ready = display.begin(0, true);
#else
    ready = display.begin(SSD1306_SWITCHCAPVCC, 0, true, false);
#endif
    if (ready) {
        display.clearDisplay();
        display.setTextSize(1);
        display.setTextWrap(false);
        display.setTextColor(1);
        display.display();
    }
    // SPI does not acknowledge a connected screen; check the display visually.
    return ready;
}

static void draw_text(int x, int y, uint8_t size, const char *text) {
    display.setTextSize(size);
    display.setCursor(x, y);
    display.print(text);
}

// The built-in font uses six pixels per character at size 1.
static uint8_t score_size(const char *digits, unsigned width, uint8_t maximum) {
    const unsigned fit = width / (6u * strlen(digits));
    return fit < maximum ? fit : maximum;
}

void oled_update(const game_t *game, page_t page, bool wand_ready,
                 bool sound_ready, uint32_t now) {
    if (!ready) return;
    if (page != PAGE_INVALID) last_confirmed_page = page;
    if (!first_frame && game->state == previous_state && game->score == previous_score &&
        static_cast<uint32_t>(now - last_frame_ms) < OLED_FRAME_MS) return;
    first_frame = false;
    last_frame_ms = now;
    previous_state = game->state;
    previous_score = game->score;

    char score[11];
    snprintf(score, sizeof(score), "%lu", static_cast<unsigned long>(game->score));
    char page_text[2] = {};
    if (last_confirmed_page != PAGE_INVALID)
        page_text[0] = static_cast<char>('0' + last_confirmed_page);
    display.clearDisplay();
    if (game->state == GAME_IDLE) {
        draw_text(0, 0, 2, "SPELLBOOK");
        draw_text(0, 20, 2, "Page");
        draw_text(60, 20, 2, page_text);
        char status[22];
        snprintf(status, sizeof(status), "Wand:%s Audio:%s",
                 wand_ready ? "OK" : "--", sound_ready ? "OK" : "--");
        draw_text(0, 41, 1, status);
        draw_text(0, 55, 1, "Squeeze to start");
    } else if (game->state == GAME_OVER) {
        draw_text(0, 0, 2, "GAME OVER");
        draw_text(0, 21, 2, "Score");
        draw_text(64, 21, score_size(score, 64, 2), score);
        draw_text(0, 41, 1, game_failure_name(game->failure));
        draw_text(0, 55, 1, "Squeeze to restart");
    } else {
        draw_text(0, 3, 2, "Score");
        draw_text(80, 3, 2, "Page");
        draw_text(0, 26, score_size(score, 76, 4), score);
        draw_text(80, 26, 4, page_text);
    }
    display.display();
}
#endif
