#pragma once
#include "platform/xiao_esp32s3.h"
#include "platform/xiao_esp32c5.h"
#if !defined(PLATFORM_XIAO_ESP32S3) && !defined(PLATFORM_XIAO_ESP32C5)
  #error "No platform selected. Add -DPLATFORM_XIAO_ESP32S3 or -DPLATFORM_XIAO_ESP32C5 to build_flags in platformio.ini."
#endif