#include <unity.h>
#include "ui/touch_input.h"
#include "ui/lcd_ui.h"

#include <cstring>

void setUp(void) {}
void tearDown(void) {}

void test_touch_debounce_ignores_glitch(void) {
    TouchInput touch(27, /*activeHigh=*/true, /*debounceMs=*/50, /*longPressMs=*/2000);
    touch.begin();

    // Brief 20ms glitch should not register as a stable press or tap
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 100));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 120));
    TEST_ASSERT_FALSE(touch.isPressed());

    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(false, 125));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(false, 200));
    TEST_ASSERT_FALSE(touch.isPressed());
}

void test_touch_short_tap_on_release(void) {
    TouchInput touch(27, /*activeHigh=*/true, /*debounceMs=*/50, /*longPressMs=*/2000);
    touch.begin();

    // Press stabilizes after 50ms
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 100));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 150));
    TEST_ASSERT_TRUE(touch.isPressed());

    // Release at 300ms -> stabilizes at 350ms -> emits ShortTap
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(false, 300));
    TEST_ASSERT_EQUAL(TouchEvent::ShortTap, touch.processState(false, 350));
    TEST_ASSERT_FALSE(touch.isPressed());
}

void test_touch_long_press_fires_once_without_tap_on_release(void) {
    TouchInput touch(27, /*activeHigh=*/true, /*debounceMs=*/50, /*longPressMs=*/2000);
    touch.begin();

    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 1000));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 1050)); // stable press at 1050

    // Before 2000ms threshold
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 3049));

    // At 2000ms held -> LongPress fires once
    TEST_ASSERT_EQUAL(TouchEvent::LongPress, touch.processState(true, 3050));

    // Continuing to hold does not re-fire
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(true, 3500));

    // Release does not emit ShortTap after LongPress
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(false, 3600));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.processState(false, 3650));
}

void test_touch_active_low_polarity(void) {
    TouchInput touch(27, /*activeHigh=*/false, /*debounceMs=*/50, /*longPressMs=*/2000);
    touch.begin();

    // Active-low mock state still feeds logical pressed via setMockRawState
    touch.setMockRawState(true);
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.update(100));
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.update(150));
    TEST_ASSERT_TRUE(touch.isPressed());

    touch.setMockRawState(false);
    TEST_ASSERT_EQUAL(TouchEvent::None, touch.update(200));
    TEST_ASSERT_EQUAL(TouchEvent::ShortTap, touch.update(250));
    TEST_ASSERT_FALSE(touch.isPressed());
}

void test_lcd_ui_cycles_all_four_screens(void) {
    LcdUi ui(0x27, 16, 2, 21, 22, 1000, 60000);
    TEST_ASSERT_TRUE(ui.begin(0));
    TEST_ASSERT_EQUAL(UiScreen::Climate, ui.getCurrentScreen());

    ui.handleTouch(TouchEvent::ShortTap, 100);
    TEST_ASSERT_EQUAL(UiScreen::SoilLight, ui.getCurrentScreen());

    ui.handleTouch(TouchEvent::ShortTap, 200);
    TEST_ASSERT_EQUAL(UiScreen::ActuatorBuffer, ui.getCurrentScreen());

    ui.handleTouch(TouchEvent::ShortTap, 300);
    TEST_ASSERT_EQUAL(UiScreen::NetworkNode, ui.getCurrentScreen());

    ui.handleTouch(TouchEvent::ShortTap, 400);
    TEST_ASSERT_EQUAL(UiScreen::Climate, ui.getCurrentScreen());
}

void test_lcd_ui_long_press_toggles_backlight_and_tap_wakes_without_advancing(void) {
    LcdUi ui(0x27, 16, 2, 21, 22, 1000, 60000);
    ui.begin(0);
    TEST_ASSERT_TRUE(ui.isBacklightOn());
    TEST_ASSERT_EQUAL(UiScreen::Climate, ui.getCurrentScreen());

    // Long press turns backlight off
    ui.handleTouch(TouchEvent::LongPress, 500);
    TEST_ASSERT_FALSE(ui.isBacklightOn());

    // Short tap while backlight is off wakes backlight without advancing screen
    ui.handleTouch(TouchEvent::ShortTap, 600);
    TEST_ASSERT_TRUE(ui.isBacklightOn());
    TEST_ASSERT_EQUAL(UiScreen::Climate, ui.getCurrentScreen());

    // Next short tap advances to SoilLight
    ui.handleTouch(TouchEvent::ShortTap, 700);
    TEST_ASSERT_EQUAL(UiScreen::SoilLight, ui.getCurrentScreen());
}

void test_lcd_ui_auto_dim_timeout_and_portal_override(void) {
    LcdUi ui(0x27, 16, 2, 21, 22, 1000, 60000);
    ui.begin(1000);
    UiSnapshot snap;
    snap.portal_active = false;

    ui.update(snap, 60999);
    TEST_ASSERT_TRUE(ui.isBacklightOn());

    // At 60000ms inactivity, backlight auto-dims off
    ui.update(snap, 61000);
    TEST_ASSERT_FALSE(ui.isBacklightOn());

    // Portal active prevents auto-dimming and displays setup overlay
    ui.setBacklight(true, 70000);
    snap.portal_active = true;
    ui.update(snap, 200000);
    TEST_ASSERT_TRUE(ui.isBacklightOn());
    TEST_ASSERT_EQUAL_STRING("Wi-Fi Setup Mode", ui.getLine0());
    TEST_ASSERT_EQUAL_STRING("IP: 192.168.4.1 ", ui.getLine1());
}

void test_lcd_ui_format_all_screens_exact_16_chars(void) {
    char l0[17];
    char l1[17];

    UiSnapshot emptySnap;
    LcdUi::formatScreen(UiScreen::Climate, emptySnap, l0, l1);
    TEST_ASSERT_EQUAL_UINT32(16, strlen(l0));
    TEST_ASSERT_EQUAL_UINT32(16, strlen(l1));
    TEST_ASSERT_EQUAL_STRING("T: --.-C     1/4", l0);
    TEST_ASSERT_EQUAL_STRING("H: --.-%        ", l1);

    LcdUi::formatScreen(UiScreen::SoilLight, emptySnap, l0, l1);
    TEST_ASSERT_EQUAL_UINT32(16, strlen(l0));
    TEST_ASSERT_EQUAL_UINT32(16, strlen(l1));
    TEST_ASSERT_EQUAL_STRING("Soil: --.-%  2/4", l0);
    TEST_ASSERT_EQUAL_STRING("Lux:   --- lx   ", l1);

    UiSnapshot s;
    s.has_reading = true;
    s.dht_valid = true;
    s.temperature_c = 27.5f;
    s.humidity_pct = 72.0f;
    s.soil_moisture_pct = 78.4f;
    s.lux = 25000.0f;
    s.valve_on = true;
    s.valve_remaining_s = 45;
    s.buffered_readings = 3;
    s.buffer_capacity = 100;
    s.has_api_attempt = true;
    s.last_api_ok = true;
    s.wifi_connected = true;
    s.wifi_rssi = -58;
    std::strncpy(s.mac_address, "AA:BB:CC:DD:EE:FF", sizeof(s.mac_address) - 1);

    LcdUi::formatScreen(UiScreen::Climate, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("T: 27.5C     1/4", l0);
    TEST_ASSERT_EQUAL_STRING("H: 72.0%        ", l1);

    LcdUi::formatScreen(UiScreen::SoilLight, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("Soil: 78.4%  2/4", l0);
    TEST_ASSERT_EQUAL_STRING("Lux: 25000 lx   ", l1);

    LcdUi::formatScreen(UiScreen::ActuatorBuffer, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("Valve:ON 45s 3/4", l0);
    TEST_ASSERT_EQUAL_STRING("Buf:  3/100  OK ", l1);

    s.valve_on = false;
    s.last_api_ok = false;
    LcdUi::formatScreen(UiScreen::ActuatorBuffer, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("Valve:OFF    3/4", l0);
    TEST_ASSERT_EQUAL_STRING("Buf:  3/100  ERR", l1);

    LcdUi::formatScreen(UiScreen::NetworkNode, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("WiFi: -58dBm 4/4", l0);
    TEST_ASSERT_EQUAL_STRING("MAC:AABBCCDDEEFF", l1);

    s.wifi_connected = false;
    s.mac_address[0] = '\0';
    LcdUi::formatScreen(UiScreen::NetworkNode, s, l0, l1);
    TEST_ASSERT_EQUAL_STRING("WiFi:Offline 4/4", l0);
    TEST_ASSERT_EQUAL_STRING("MAC:------------", l1);
}

int run_ui_tests() {
    UNITY_BEGIN();
    RUN_TEST(test_touch_debounce_ignores_glitch);
    RUN_TEST(test_touch_short_tap_on_release);
    RUN_TEST(test_touch_long_press_fires_once_without_tap_on_release);
    RUN_TEST(test_touch_active_low_polarity);
    RUN_TEST(test_lcd_ui_cycles_all_four_screens);
    RUN_TEST(test_lcd_ui_long_press_toggles_backlight_and_tap_wakes_without_advancing);
    RUN_TEST(test_lcd_ui_auto_dim_timeout_and_portal_override);
    RUN_TEST(test_lcd_ui_format_all_screens_exact_16_chars);
    return UNITY_END();
}

#if defined(ARDUINO)
void setup() {
    run_ui_tests();
}
void loop() {}
#else
int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    return run_ui_tests();
}
#endif
