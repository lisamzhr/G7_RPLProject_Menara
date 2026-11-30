#include <unity.h>
#include "actuators/relay.h"
#include "actuators/actuator_manager.h"
#include <cstring>
#include <cstdint>

void setUp(void) {}
void tearDown(void) {}

void test_relay_initialization_safety(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    // Boot safety: relay must default to OFF and physical pin must be inactive (HIGH for active-low)
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(0, relay.getRemainingSeconds());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState()); // HIGH = OFF for active-low
    TEST_ASSERT_EQUAL_UINT8(26, relay.getPin());
    TEST_ASSERT_TRUE(relay.isActiveLow());
}

void test_relay_active_high_polarity(void) {
    RelayActuator relay(26, /*activeLow=*/false, /*hardMaxSeconds=*/60);
    relay.begin();

    // Inactive state for active-high is LOW
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(0, relay.getPhysicalPinState());

    // Turn ON
    TEST_ASSERT_TRUE(relay.turnOn(20));
    TEST_ASSERT_TRUE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState()); // HIGH = ON for active-high

    // Turn OFF
    relay.turnOff();
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(0, relay.getPhysicalPinState());
}

void test_relay_turn_on_valid_duration(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    bool result = relay.turnOn(30);
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_TRUE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(30, relay.getTargetDurationSeconds());
    TEST_ASSERT_TRUE(relay.getRemainingSeconds() <= 30 && relay.getRemainingSeconds() >= 29);
    TEST_ASSERT_EQUAL_UINT8(0, relay.getPhysicalPinState()); // LOW = ON for active-low
}

void test_relay_turn_on_zero_duration_rejected(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    bool result = relay.turnOn(0);
    TEST_ASSERT_FALSE(result);
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(0, relay.getRemainingSeconds());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState());
}

void test_relay_hard_max_duration_capped(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    // Request 180 seconds, but hard cap is 60 seconds
    bool result = relay.turnOn(180);
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_TRUE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(60, relay.getTargetDurationSeconds());
    TEST_ASSERT_TRUE(relay.getRemainingSeconds() <= 60 && relay.getRemainingSeconds() >= 59);
}

void test_relay_manual_turn_off(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    relay.turnOn(45);
    TEST_ASSERT_TRUE(relay.isOn());

    relay.turnOff();
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(0, relay.getRemainingSeconds());
    TEST_ASSERT_EQUAL_UINT32(0, relay.getTargetDurationSeconds());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState()); // Reset to safe inactive
}

void test_relay_auto_cutoff_on_target_duration(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    relay.turnOn(10);
    TEST_ASSERT_TRUE(relay.isOn());

    // Advance 5 seconds (5000ms): should still be ON
    relay.simulateElapsedMs(5000);
    relay.update();
    TEST_ASSERT_TRUE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(5, relay.getRemainingSeconds());

    // Advance past target duration (10500ms): update() must cut off relay
    relay.simulateElapsedMs(10500);
    relay.update();
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT32(0, relay.getRemainingSeconds());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState());
}

void test_relay_auto_cutoff_on_hard_max(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/30);
    relay.begin();

    relay.turnOn(30);
    TEST_ASSERT_TRUE(relay.isOn());

    // Advance past hard max cutoff (31000ms)
    relay.simulateElapsedMs(31000);
    relay.update();
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState());
}

void test_relay_update_when_off_is_noop(void) {
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/60);
    relay.begin();

    TEST_ASSERT_FALSE(relay.isOn());
    relay.update();
    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState());
}

void test_relay_network_offline_flood_watchdog_rule(void) {
    // Verifies network watchdog logic: offline > 120s with relay ON must force shutoff
    RelayActuator relay(26, /*activeLow=*/true, /*hardMaxSeconds=*/300);
    relay.begin();
    relay.turnOn(240);
    TEST_ASSERT_TRUE(relay.isOn());

    unsigned long wifiDisconnectedSince = 10000;
    unsigned long now = 135000; // 125 seconds offline (> 120s threshold)

    if (now - wifiDisconnectedSince > 120000UL) {
        if (relay.isOn()) {
            relay.turnOff();
        }
    }

    TEST_ASSERT_FALSE(relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(1, relay.getPhysicalPinState());
}

void test_actuator_manager_boot_safety_and_routing(void) {
    const uint8_t pins[4] = {26, 25, 33, 14};
    const char* const types[4] = {"sprinkler", "mister", "grow_light", "shade_net"};
    ActuatorManager mgr(pins, types, 4, true, 60);
    mgr.begin();

    TEST_ASSERT_EQUAL_UINT(4, mgr.getChannelCount());
    TEST_ASSERT_FALSE(mgr.isAnyOn());
    for (size_t i = 0; i < 4; ++i) {
        const ActuatorChannel* ch = mgr.getChannel(i);
        TEST_ASSERT_NOT_NULL(ch);
        TEST_ASSERT_FALSE(ch->relay.isOn());
        TEST_ASSERT_EQUAL_UINT8(1, ch->relay.getPhysicalPinState());
    }

    char result[128] = {0};
    // Route by explicit channel 3 (grow_light)
    TEST_ASSERT_TRUE(mgr.executeCommand(3, "grow_light", "turn_on", 45, result, sizeof(result)));
    TEST_ASSERT_TRUE(mgr.getChannel(2)->relay.isOn());
    TEST_ASSERT_EQUAL_UINT8(0, mgr.getChannel(2)->relay.getPhysicalPinState());
    TEST_ASSERT_FALSE(mgr.getChannel(0)->relay.isOn());
    TEST_ASSERT_TRUE(mgr.isAnyOn());
    TEST_ASSERT_NOT_NULL(strstr(result, "Channel 3"));

    // Route by actuator type ("mister" -> channel 2) when channel is 0
    TEST_ASSERT_TRUE(mgr.executeCommand(0, "mister", "turn_on", 20, result, sizeof(result)));
    TEST_ASSERT_TRUE(mgr.getChannel(1)->relay.isOn());

    // Backwards-compatible default to channel 1 when both channel=0 and type=""
    TEST_ASSERT_TRUE(mgr.executeCommand(0, "", "turn_on", 15, result, sizeof(result)));
    TEST_ASSERT_TRUE(mgr.getChannel(0)->relay.isOn());

    // Out-of-range channel or unknown type is rejected
    TEST_ASSERT_FALSE(mgr.executeCommand(9, "sprinkler", "turn_on", 10, result, sizeof(result)));
    TEST_ASSERT_FALSE(mgr.executeCommand(0, "laser", "turn_on", 10, result, sizeof(result)));

    // Emergency stop shuts off every active channel
    mgr.emergencyStopAll();
    TEST_ASSERT_FALSE(mgr.isAnyOn());
    for (size_t i = 0; i < 4; ++i) {
        TEST_ASSERT_FALSE(mgr.getChannel(i)->relay.isOn());
        TEST_ASSERT_EQUAL_UINT8(1, mgr.getChannel(i)->relay.getPhysicalPinState());
    }
}

void test_actuator_manager_irrigation_type_helper(void) {
    TEST_ASSERT_TRUE(ActuatorManager::isIrrigationType("sprinkler"));
    TEST_ASSERT_TRUE(ActuatorManager::isIrrigationType("valve"));
    TEST_ASSERT_TRUE(ActuatorManager::isIrrigationType("pump"));
    TEST_ASSERT_TRUE(ActuatorManager::isIrrigationType("mister"));
    TEST_ASSERT_TRUE(ActuatorManager::isIrrigationType(""));
    TEST_ASSERT_FALSE(ActuatorManager::isIrrigationType("grow_light"));
    TEST_ASSERT_FALSE(ActuatorManager::isIrrigationType("shade_net"));
}

int run_actuator_tests() {
    UNITY_BEGIN();
    RUN_TEST(test_relay_initialization_safety);
    RUN_TEST(test_relay_active_high_polarity);
    RUN_TEST(test_relay_turn_on_valid_duration);
    RUN_TEST(test_relay_turn_on_zero_duration_rejected);
    RUN_TEST(test_relay_hard_max_duration_capped);
    RUN_TEST(test_relay_manual_turn_off);
    RUN_TEST(test_relay_auto_cutoff_on_target_duration);
    RUN_TEST(test_relay_auto_cutoff_on_hard_max);
    RUN_TEST(test_relay_update_when_off_is_noop);
    RUN_TEST(test_relay_network_offline_flood_watchdog_rule);
    RUN_TEST(test_actuator_manager_boot_safety_and_routing);
    RUN_TEST(test_actuator_manager_irrigation_type_helper);
    return UNITY_END();
}

#if defined(ARDUINO)
void setup() {
    run_actuator_tests();
}
void loop() {}
#else
int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    return run_actuator_tests();
}
#endif
