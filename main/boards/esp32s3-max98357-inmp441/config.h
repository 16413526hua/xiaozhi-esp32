#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// Speaker: MAX98357A (I2S DAC + class-D amp, TX only, no control bus)
// Mic:     INMP441   (I2S MEMS mic, RX only, no control bus)
#define AUDIO_I2S_METHOD_SIMPLEX

// Wiring: MAX98357A  VIN->5V  GND->GND  LRC->GPIO7  BCLK->GPIO15  DIN->GPIO6  SD->3V3(or NC)
//         INMP441    VDD->3V3 GND->GND  SCK->GPIO16 WS->GPIO17    SD->GPIO5   L/R->GND(left ch)

#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_6

#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_16
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_17
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_5

#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define BUILTIN_LED_GPIO        GPIO_NUM_48

// MCP test lamp
#define LAMP_GPIO               GPIO_NUM_18

#endif // _BOARD_CONFIG_H_
