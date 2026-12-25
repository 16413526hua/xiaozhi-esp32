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
        i2c_device_config_t dev_cfg = {};
        dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        dev_cfg.device_address = AUDIO_CODEC_ES8311_ADDR >> 1;
        dev_cfg.scl_speed_hz = 100000;
        i2c_master_dev_handle_t dev = nullptr;
        esp_err_t e = i2c_master_bus_add_device(codec_i2c_bus_, &dev_cfg, &dev);
        if (e != ESP_OK || dev == nullptr) {
            ESP_LOGI(TAG, "probe adddev failed: %s", esp_err_to_name(e));
            return;
        }
        uint8_t reg, val, w[2];
        reg = 0x00; val = 0xFF;
        e = i2c_master_transmit_receive(dev, &reg, 1, &val, 1, 100);
        ESP_LOGI(TAG, "A read0=%s val=0x%02X", esp_err_to_name(e), val);
        w[0] = 0x00; w[1] = 0x1F;
        e = i2c_master_transmit(dev, w, 2, 100);
        ESP_LOGI(TAG, "B write 0x1F=%s", esp_err_to_name(e));
        reg = 0x00; val = 0xFF;
        e = i2c_master_transmit_receive(dev, &reg, 1, &val, 1, 100);
        ESP_LOGI(TAG, "C readback=%s val=0x%02X", esp_err_to_name(e), val);
        w[0] = 0x00; w[1] = 0x80;
        e = i2c_master_transmit(dev, w, 2, 100);
        ESP_LOGI(TAG, "D write 0x80=%s", esp_err_to_name(e));
        reg = 0x00; val = 0xFF;
        e = i2c_master_transmit_receive(dev, &reg, 1, &val, 1, 100);
        ESP_LOGI(TAG, "E readback=%s val=0x%02X", esp_err_to_name(e), val);
        w[0] = 0x00; w[1] = 0x1F;
        e = i2c_master_transmit(dev, w, 2, 100);
        ESP_LOGI(TAG, "F restore 0x1F=%s", esp_err_to_name(e));
        i2c_master_bus_rm_device(dev);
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
