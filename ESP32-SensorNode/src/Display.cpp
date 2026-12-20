
#include "Display.h"
#include <TFT_eSPI.h>

// ================= CONFIGURATION =================

#define SCREEN_WIDTH       320
#define SCREEN_HEIGHT      240

#define DRAW_BUF_LINES     40

// ================= TFT OBJECT =================

static TFT_eSPI tft = TFT_eSPI();

// LVGL drawing buffer
static uint16_t draw_buffer[
    SCREEN_WIDTH * DRAW_BUF_LINES
];

// ================= FLUSH CALLBACK =================

static void display_flush(
    lv_display_t *disp,
    const lv_area_t *area,
    uint8_t *px_map
) {
    uint32_t width =
        area->x2 - area->x1 + 1;

    uint32_t height =
        area->y2 - area->y1 + 1;

    tft.startWrite();

    tft.setAddrWindow(
        area->x1,
        area->y1,
        width,
        height
    );

    tft.pushColors(
        reinterpret_cast<uint16_t *>(px_map),
        width * height,
        true
    );

    tft.endWrite();

    // Notify LVGL that transfer is completed
    lv_display_flush_ready(disp);
}

// ================= INITIALIZATION =================


bool display_init() {

    Serial.println("[DISPLAY 1] Before tft.init()");

    tft.init();

    Serial.println("[DISPLAY 2] After tft.init()");

    tft.setRotation(1);

    Serial.printf(
        "[DISPLAY] Resolution: %d x %d\n",
        tft.width(),
        tft.height()
    );

    tft.fillScreen(TFT_BLACK);

    Serial.println("[DISPLAY 3] TFT ready");

    // Create LVGL display
    Serial.println("[DISPLAY 4] Before lv_display_create()");

    lv_display_t *display = lv_display_create(
        SCREEN_WIDTH,
        SCREEN_HEIGHT
    );

    if (display == nullptr) {
        Serial.println("[ERROR] lv_display_create returned NULL");
        return false;
    }

    Serial.println("[DISPLAY 5] Display object created");

    // Set color format
    lv_display_set_color_format(
        display,
        LV_COLOR_FORMAT_RGB565
    );

    // Register flush callback
    lv_display_set_flush_cb(
        display,
        display_flush
    );

    Serial.println("[DISPLAY 6] Flush callback registered");

    // Register buffer
    lv_display_set_buffers(
        display,
        draw_buffer,
        nullptr,
        sizeof(draw_buffer),
        LV_DISPLAY_RENDER_MODE_PARTIAL
    );

    Serial.println("[DISPLAY 7] Buffer registered");

    return true;
}
