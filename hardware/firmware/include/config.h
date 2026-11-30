#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#endif

// ==============================================================================
// Mock Environment Toggle
// Set to 1 to simulate sensor inputs without physical hardware
// (Can also be enabled via build_flags: -D MOCK_ENVIRONMENT=1)
// ==============================================================================
#ifndef MOCK_ENVIRONMENT
#define MOCK_ENVIRONMENT        0
#endif

// ==============================================================================
// Hardware Pin Definitions
// ==============================================================================
#define DHT_PIN                 4    // GPIO4: DHT22 Data line
#define DHT_TYPE                DHT22

#define SOIL_PIN                32   // GPIO34: Capacitive Soil Moisture Analog (ADC1_CH6)

#define I2C_SDA_PIN             21   // GPIO21: BH1750 I2C Data
#define I2C_SCL_PIN             22   // GPIO22: BH1750 I2C Clock

#define RELAY_PIN               26   // GPIO26: Active-Low Sprinkler Relay (Channel 1)
#define RELAY_ACTIVE_LOW        true

// Multi-Channel Actuator Relay Pin Mapping (4-Channel Relay Module)
#define ACTUATOR_CHANNEL_COUNT  4
#define RELAY_CH1_PIN           26   // Channel 1: sprinkler / valve / pump
#define RELAY_CH2_PIN           25   // Channel 2: mister
#define RELAY_CH3_PIN           33   // Channel 3: grow_light
#define RELAY_CH4_PIN           14   // Channel 4: shade_net

// Optional visual status LED on ESP32 DevKit (GPIO2)
#define STATUS_LED_PIN          2

// Onboard BOOT Button on ESP32 DevKit (GPIO0, Active-LOW)
// Hold on boot for 3s to trigger Wi-Fi Captive Portal setup
#define CONFIG_BUTTON_PIN       0
#define CONFIG_BUTTON_HOLD_SEC  3

// ==============================================================================
// 16x2 I2C LCD & Capacitive Touch UI Configuration
// ==============================================================================
#define LCD_I2C_ADDR             0x27   // PCF8574 I2C backpack address (alt: 0x3F)
#define LCD_COLS                 16
#define LCD_ROWS                 2
#define LCD_REFRESH_INTERVAL_MS  1000   // Periodic screen refresh cadence (1s)
#define LCD_BACKLIGHT_TIMEOUT_MS 60000  // Auto-dim backlight after 60s inactivity (0 = disabled)

#define TOUCH_PIN                27     // GPIO27: TTP223 digital capacitive touch output (HIGH = touched)
#define TOUCH_ACTIVE_HIGH        true
#define TOUCH_DEBOUNCE_MS        50     // Debounce window
#define TOUCH_LONG_PRESS_MS      2000   // 2s hold toggles backlight

// ==============================================================================
// Captive Portal Onboarding Configuration
// ==============================================================================
#define PORTAL_AP_SSID_PREFIX   "RoofGarden-Setup"
#define PORTAL_AP_PASSWORD      ""     // Empty for Open AP (instant auto-detect), >= 8 chars for WPA2-PSK
#define PORTAL_TIMEOUT_MS       300000 // 5 minutes inactivity timeout
#define PORTAL_DNS_PORT         53
#define PORTAL_HTTP_PORT        80

// ==============================================================================
// Timing Intervals (Seconds / Milliseconds)
// ==============================================================================
#define SEND_INTERVAL_S         15  // Production reading interval: 5 minutes
#define MOCK_SEND_INTERVAL_S    15   // Mock environment interval: 15 seconds (fast feedback)
#define COMMAND_POLL_INTERVAL_S 15   // Poll pending commands every 15 seconds
#define HEARTBEAT_INTERVAL_S    60   // Report node & actuator channel health every 60 seconds
#define NTP_SYNC_INTERVAL_S     3600 // NTP resync every 1 hour

#if MOCK_ENVIRONMENT
#define EFFECTIVE_SEND_INTERVAL_S MOCK_SEND_INTERVAL_S
#else
#define EFFECTIVE_SEND_INTERVAL_S SEND_INTERVAL_S
#endif

// ==============================================================================
// Mock Environment Simulation Constants
// ==============================================================================
#define MOCK_INITIAL_SOIL_PCT   78.0f // Initial soil moisture %
#define MOCK_WATER_ABSORB_RATE  0.45f // % moisture increase per second of watering
#define MOCK_SOIL_DRY_RATE      0.02f // % moisture drop per second

// ==============================================================================
// Capacitive Soil Moisture Calibration Constants
// Note: To be calibrated with individual sensor in air vs cup of water
// ==============================================================================
#define SOIL_DRY_RAW            3200 // Raw 12-bit ADC in ambient air (0% moisture)
#define SOIL_WET_RAW            1400 // Raw 12-bit ADC fully submerged in water (100% moisture)
#define SOIL_SAMPLES_COUNT      10   // Median filter sample count

// ==============================================================================
// Fail-Safe Protections
// ==============================================================================
#define RELAY_MAX_ON_SECONDS    60   // Hard cap: relay automatically cuts off after 60s
#define NETWORK_TIMEOUT_MS      10000 // HTTP request timeout: 10s
#define BUFFER_MAX_READINGS     100  // In-RAM ring buffer capacity for offline resilience
