#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// ============================================================
// 自制板：ESP32-S3-N16R8 + ES8311(+NS4150B) + ST7789 240x320 7PIN
// ============================================================

// —— 采样率 ——
// Es8311AudioCodec 构造函数里有 assert(input == output)，两者必须相同。
#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// —— ES8311 全双工 I2S ——
#define AUDIO_I2S_GPIO_MCLK GPIO_NUM_16   // 必须接，否则 codec 不出声也不录音
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_7
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_6    // ESP32 -> ES8311 的 DIN
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_5    // ES8311 的 DOUT -> ESP32

// —— ES8311 寄存器控制 I2C ——
#define AUDIO_CODEC_I2C_SDA_PIN GPIO_NUM_8
#define AUDIO_CODEC_I2C_SCL_PIN GPIO_NUM_9

// —— NS4150B 功放使能（SHDN，高电平工作，悬空即静音）——
#define AUDIO_CODEC_PA_PIN      GPIO_NUM_4
// 官方常量 0x30（8bit 写地址）；若日志报 I2C 无应答，改成 0x18
#define AUDIO_CODEC_ES8311_ADDR 0x30

// —— 板载 ——
#define BUILTIN_LED_GPIO        GPIO_NUM_48
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define TOUCH_BUTTON_GPIO       GPIO_NUM_NC
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_NC
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_NC

// —— ST7789 240x320 SPI 屏 ——
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_42
#define DISPLAY_MOSI_PIN      GPIO_NUM_47
#define DISPLAY_CLK_PIN       GPIO_NUM_21
#define DISPLAY_DC_PIN        GPIO_NUM_40
#define DISPLAY_RST_PIN       GPIO_NUM_45
#define DISPLAY_CS_PIN        GPIO_NUM_41

#define DISPLAY_WIDTH   240
#define DISPLAY_HEIGHT  320
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y false
#define DISPLAY_SWAP_XY false
// IPS 屏保持 true；开机整屏反色（白变黑）就改 false
#define DISPLAY_INVERT_COLOR    true
#define DISPLAY_RGB_ORDER  LCD_RGB_ELEMENT_ORDER_RGB
#define DISPLAY_OFFSET_X  0
#define DISPLAY_OFFSET_Y  0
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false
// 花屏/雪花改 3
#define DISPLAY_SPI_MODE 0

// MCP 演示用的灯
#define LAMP_GPIO GPIO_NUM_18

#endif // _BOARD_CONFIG_H_
// build trigger
