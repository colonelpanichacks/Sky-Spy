#ifdef PLATFORM_XIAO_ESP32C5
  #define BOARD_NAME           "XIAO ESP32-C5 (Dual-Band)"
  #define BUZZER_PIN           4    // GPIO4 (physical D2, same pad as S3), PWM-capable
  #define LED_PIN              8    // GPIO8, onboard LED
  #define LED_INVERTED         0    // 0 = active-high
  #define DUAL_BAND_ENABLED    1    // 5 GHz channel hopping
  #define TASK_PINNING_ENABLED 0    // single-core: plain xTaskCreate
#endif