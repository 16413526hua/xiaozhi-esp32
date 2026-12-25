#include "wifi_board.h"
#include "codecs/es8311_audio_codec.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "mcp_server.h"
#include "lamp_controller.h"
#include "led/single_led.h"

#include <esp_log.h>
#include <driver/i2c_master.h>

#define TAG "Es8311Board"

class Esp32S3Es8311St7789Board : public WifiBoard {
private:
    Button boot_button_;
    i2c_master_bus_handle_t codec_i2c_bus_ = nullptr;

    void ProbeCodecBus() {
        for (int i = 0; i < 2; i++) {
            int khz = (i == 0) ? 100 : 20;
            i2c_device_config_t dev_cfg = {};
            dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
            dev_cfg.device_address = AUDIO_CODEC_ES8311_ADDR >> 1;
            dev_cfg.scl_speed_hz = khz * 1000;
            i2c_master_dev_handle_t dev = nullptr;
            esp_err_t e1 = i2c_master_bus_add_device(codec_i2c_bus_, &dev_cfg, &dev);
            if (e1 != ESP_OK || dev == nullptr) {
                ESP_LOGI(TAG, "[%dk] adddev=%s", khz, esp_err_to_name(e1));
                continue;
            }
            uint8_t w[2] = {0x00, 0x80};
            esp_err_t e2 = i2c_master_transmit(dev, w, 2, 100);
            uint8_t reg = 0x00, val = 0xFF;
            esp_err_t e3 = i2c_master_transmit_receive(dev, &reg, 1, &val, 1, 100);
            ESP_LOGI(TAG, "[%dk] adddev=OK write=%s read=%s val=0x%02X",
                     khz, esp_err_to_name(e2), esp_err_to_name(e3), val);
            i2c_master_bus_rm_device(dev);
        }
    }

    void InitializeAudioI2c() {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port = I2C_NUM_0;
        bus_cfg.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
        bus_cfg.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
        bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        bus_cfg.flags.enable_internal_pullup = true;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &codec_i2c_bus_));
        esp_err_t probe = i2c_master_probe(codec_i2c_bus_, AUDIO_CODEC_ES8311_ADDR >> 1, 200);
        ESP_LOGI(TAG, "probe 7bit 0x%02X -> %s", AUDIO_CODEC_ES8311_ADDR >> 1, esp_err_to_name(probe));
        ProbeCodecBus();
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
    }

    void InitializeTools() {
        static LampController lamp(LAMP_GPIO);
    }

public:
    Esp32S3Es8311St7789Board() :
        boot_button_(BOOT_BUTTON_GPIO) {
        InitializeAudioI2c();
        InitializeButtons();
        InitializeTools();
    }

    virtual Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static Es8311AudioCodec audio_codec(
            codec_i2c_bus_,
            I2C_NUM_0,
            AUDIO_INPUT_SAMPLE_RATE,
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK,
            AUDIO_I2S_GPIO_BCLK,
            AUDIO_I2S_GPIO_WS,
            AUDIO_I2S_GPIO_DOUT,
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN,
            AUDIO_CODEC_ES8311_ADDR,
            true,
            false);
        return &audio_codec;
    }
};

DECLARE_BOARD(Esp32S3Es8311St7789Board);
