#ifdef PLATFORM_XIAO_ESP32S3
  #define BOARD_NAME           "XIAO ESP32-S3 (2.4GHz)"
  #define BUZZER_PIN           3    // GPIO3 (physical D2), PWM-capable
  #define LED_PIN              21   // GPIO21, onboard orange LED
  #define LED_INVERTED         1    // 1 = active-low
  #define DUAL_BAND_ENABLED    0    // no 5 GHz radio
  #define TASK_PINNING_ENABLED 1    // dual-core: pin tasks to cores
#endif