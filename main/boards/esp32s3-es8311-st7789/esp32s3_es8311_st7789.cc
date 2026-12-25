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

// 无屏版本：ES8311 音频 + BOOT 键 + 板载 LED
class Esp32S3Es8311St7789Board : public WifiBoard {
private:
    i2c_master_bus_handle_t codec_i2c_bus_ = nullptr;
    Button boot_button_;

    void InitializeAudioI2c() {
        i2c_master_bus_config_t bus_config = {};
        bus_config.i2c_port = I2C_NUM_0;
        bus_config.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
        bus_config.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
        bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_config.glitch_ignore_cnt = 7;
        bus_config.intr_priority = 0;
        bus_config.trans_queue_depth = 0;
        bus_config.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &codec_i2c_bus_));
    }

    void ScanI2cBus() {
        ESP_LOGI(TAG, "I2C scan start (SDA=%d SCL=%d)",
                 AUDIO_CODEC_I2C_SDA_PIN, AUDIO_CODEC_I2C_SCL_PIN);
        int found = 0;
        for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
            if (i2c_master_probe(codec_i2c_bus_, addr, 200) == ESP_OK) {
                ESP_LOGI(TAG, "I2C device found at 0x%02X", addr);
                found++;
            }
        }
        ESP_LOGI(TAG, "I2C scan done, %d device(s) found", found);
    }

    // 直接对 codec 地址做寄存器写+读，并在三种速率下各试一次
    void ProbeWriteAtSpeed(int hz) {
        i2c_device_config_t cfg = {};
        cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        cfg.device_address = AUDIO_CODEC_ES8311_ADDR;
        cfg.scl_speed_hz = hz;
        i2c_master_dev_handle_t dev = nullptr;
        esp_err_t e = i2c_master_bus_add_device(codec_i2c_bus_, &cfg, &dev);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "add dev @%dHz failed: %s", hz, esp_err_to_name(e));
            return;
        }
        uint8_t w[2] = {0x00, 0x00};
        e = i2c_master_transmit(dev, w, 2, 200);
        ESP_LOGI(TAG, "write reg0x00 @%dHz -> %s", hz, esp_err_to_name(e));
        uint8_t r = 0x01;
        uint8_t v = 0;
        esp_err_t e2 = i2c_master_transmit_receive(dev, &r, 1, &v, 1, 200);
        ESP_LOGI(TAG, "read reg0x01 @%dHz -> %s val=0x%02X", hz, esp_err_to_name(e2), v);
        i2c_master_bus_rm_device(dev);
    }

    void ProbeWriteTest() {
        ProbeWriteAtSpeed(100000);
        ProbeWriteAtSpeed(50000);
        ProbeWriteAtSpeed(20000);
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
        ScanI2cBus();
        ProbeWriteTest();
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
