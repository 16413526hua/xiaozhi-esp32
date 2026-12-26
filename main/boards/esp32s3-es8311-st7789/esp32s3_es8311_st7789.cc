// TEST BUILD rev3: ES8311 use_mclk + stereo + 1kHz square + mic level probe
#include "wifi_board.h"
#include "audio_codec.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "mcp_server.h"
#include "lamp_controller.h"
#include "led/single_led.h"

#include <esp_log.h>
#include <driver/i2c_master.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mutex>
#include <cstring>
#include <math.h>

#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"

#define TAG "Es8311Board"

struct BoardI2cCtrl {
    audio_codec_ctrl_if_t base;
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint8_t addr7;
};

static int BoardCtrlOpen(const audio_codec_ctrl_if_t *ctrl, void *cfg, int cfg_size)
{
    BoardI2cCtrl *c = (BoardI2cCtrl *)ctrl;
    if (c->dev != nullptr) { return ESP_CODEC_DEV_OK; }
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = c->addr7;
    dc.scl_speed_hz = 100000;
    esp_err_t e = i2c_master_bus_add_device(c->bus, &dc, &c->dev);
    ESP_LOGI(TAG, "ctrl add 0x%02X -> %s", c->addr7, esp_err_to_name(e));
    return (e == ESP_OK) ? ESP_CODEC_DEV_OK : ESP_CODEC_DEV_DRV_ERR;
}

static bool BoardCtrlIsOpen(const audio_codec_ctrl_if_t *ctrl)
{
    return ((BoardI2cCtrl *)ctrl)->dev != nullptr;
}

static int BoardCtrlWrite(const audio_codec_ctrl_if_t *ctrl, int reg, int reg_len, void *data, int data_len)
{
    BoardI2cCtrl *c = (BoardI2cCtrl *)ctrl;
    if (c->dev == nullptr) { return ESP_CODEC_DEV_WRONG_STATE; }
    if (reg_len + data_len > 8) { return ESP_CODEC_DEV_WRITE_FAIL; }
    uint8_t buf[8] = {};
    int i = 0;
    if (reg_len > 1) { buf[i++] = (uint8_t)(reg >> 8); buf[i++] = (uint8_t)(reg & 0xFF); }
    else { buf[i++] = (uint8_t)(reg & 0xFF); }
    if (data != nullptr && data_len > 0) { memcpy(&buf[i], data, data_len); i += data_len; }
    esp_err_t e = i2c_master_transmit(c->dev, buf, i, 100);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "write reg 0x%02X -> %s", reg, esp_err_to_name(e));
        return ESP_CODEC_DEV_WRITE_FAIL;
    }
    return ESP_CODEC_DEV_OK;
}

static int BoardCtrlRead(const audio_codec_ctrl_if_t *ctrl, int reg, int reg_len, void *data, int data_len)
{
    BoardI2cCtrl *c = (BoardI2cCtrl *)ctrl;
    if (c->dev == nullptr) { return ESP_CODEC_DEV_WRONG_STATE; }
    uint8_t rbuf[2] = {};
    if (reg_len > 1) { rbuf[0] = (uint8_t)(reg >> 8); rbuf[1] = (uint8_t)(reg & 0xFF); }
    else { rbuf[0] = (uint8_t)(reg & 0xFF); }
    esp_err_t e = i2c_master_transmit_receive(c->dev, rbuf, reg_len, (uint8_t *)data, data_len, 100);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "read reg 0x%02X -> %s", reg, esp_err_to_name(e));
        return ESP_CODEC_DEV_READ_FAIL;
    }
    return ESP_CODEC_DEV_OK;
}

static int BoardCtrlGetInfo(const audio_codec_ctrl_if_t *ctrl, audio_codec_ctrl_info_t *info)
{
    BoardI2cCtrl *c = (BoardI2cCtrl *)ctrl;
    if (info == nullptr) { return ESP_CODEC_DEV_INVALID_ARG; }
    info->type = AUDIO_CODEC_CTRL_I2C;
    info->i2c.addr = (uint16_t)(c->addr7 << 1);
    info->i2c.port = 0;
    return ESP_CODEC_DEV_OK;
}

static int BoardCtrlClose(const audio_codec_ctrl_if_t *ctrl)
{
    BoardI2cCtrl *c = (BoardI2cCtrl *)ctrl;
    if (c->dev != nullptr) {
        i2c_master_bus_rm_device(c->dev);
        c->dev = nullptr;
    }
    return ESP_CODEC_DEV_OK;
}

class Es8311BoardCodec : public AudioCodec {
private:
    gpio_num_t pa_pin_;
    bool pa_inverted_;
    std::mutex data_if_mutex_;
    const audio_codec_data_if_t *data_if_ = nullptr;
    const audio_codec_gpio_if_t *gpio_if_ = nullptr;
    const audio_codec_if_t *codec_if_ = nullptr;
    esp_codec_dev_handle_t dev_ = nullptr;
    BoardI2cCtrl ctrl_ = {};
    i2s_std_config_t std_cfg_ = {};
    std::vector<int16_t> tx_buf_;
    std::vector<int16_t> rx_buf_;
    void LogMicLevel();
    static void MicProbeTask(void *arg);

    void CreateDuplexChannels(gpio_num_t mclk, gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din);
    void EnableChannels();
    void UpdateDeviceState();

public:
    Es8311BoardCodec(i2c_master_bus_handle_t bus, int input_rate, int output_rate,
                     gpio_num_t mclk, gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din,
                     gpio_num_t pa_pin, uint8_t addr, bool use_mclk, bool pa_inverted);
    ~Es8311BoardCodec() override;

    void SetOutputVolume(int volume) override;
    void EnableInput(bool enable) override;
    void EnableOutput(bool enable) override;
    int Read(int16_t *dest, int samples) override;
    int Write(const int16_t *data, int samples) override;
};

void Es8311BoardCodec::LogMicLevel()
{
    std::lock_guard<std::mutex> lock(data_if_mutex_);
    if (dev_ == nullptr) {
        ESP_LOGI(TAG, "mic probe: codec closed, skip");
        return;
    }
    rx_buf_.resize(2048);
    double sumsq = 0;
    int peak = 0;
    int cnt = 0;
    for (int k = 0; k < 6; k++) {
        int e = esp_codec_dev_read(dev_, (void *)rx_buf_.data(), 2048 * sizeof(int16_t));
        if (e != 0) {
            ESP_LOGE(TAG, "mic probe read err %d", e);
            return;
        }
        for (int i = 0; i < 1024; i++) {
            int v = rx_buf_[2 * i];
            sumsq += (double)v * (double)v;
            int a = v < 0 ? -v : v;
            if (a > peak) {
                peak = a;
            }
            cnt++;
        }
    }
    double rms = cnt > 0 ? sqrt(sumsq / cnt) : 0.0;
    ESP_LOGI(TAG, "mic probe: samples=%d rms=%.1f peak=%d", cnt, rms, peak);
}

void Es8311BoardCodec::MicProbeTask(void *arg)
{
    Es8311BoardCodec *self = (Es8311BoardCodec *)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(2500));
        self->LogMicLevel();
    }
}

Es8311BoardCodec::Es8311BoardCodec(i2c_master_bus_handle_t bus, int input_rate, int output_rate,
    gpio_num_t mclk, gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din,
    gpio_num_t pa_pin, uint8_t addr, bool use_mclk, bool pa_inverted)
{
    duplex_ = true;
    input_reference_ = false;
    input_channels_ = 1;
    input_sample_rate_ = input_rate;
    output_sample_rate_ = output_rate;
    pa_pin_ = pa_pin;
    pa_inverted_ = pa_inverted;
    input_gain_ = 30;

    CreateDuplexChannels(mclk, bclk, ws, dout, din);

    audio_codec_i2s_cfg_t i2s_cfg = {};
    i2s_cfg.port = I2S_NUM_0;
    i2s_cfg.rx_handle = rx_handle_;
    i2s_cfg.tx_handle = tx_handle_;
    data_if_ = audio_codec_new_i2s_data(&i2s_cfg);
    assert(data_if_ != nullptr);

    ctrl_.base.open = BoardCtrlOpen;
    ctrl_.base.is_open = BoardCtrlIsOpen;
    ctrl_.base.read_reg = BoardCtrlRead;
    ctrl_.base.write_reg = BoardCtrlWrite;
    ctrl_.base.get_info = BoardCtrlGetInfo;
    ctrl_.base.close = BoardCtrlClose;
    ctrl_.bus = bus;
    ctrl_.addr7 = (uint8_t)(addr >> 1);
    BoardCtrlOpen(&ctrl_.base, nullptr, 0);

    uint8_t rv = 0x1F;
    int rr = ctrl_.base.write_reg(&ctrl_.base, 0x00, 1, &rv, 1);
    ESP_LOGI(TAG, "soft reset write -> %d", rr);
    vTaskDelay(pdMS_TO_TICKS(5));

    gpio_if_ = audio_codec_new_gpio();
    assert(gpio_if_ != nullptr);

    es8311_codec_cfg_t cfg = {};
    cfg.ctrl_if = &ctrl_.base;
    cfg.gpio_if = gpio_if_;
    cfg.codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH;
    cfg.pa_pin = pa_pin;
    cfg.use_mclk = true;  // TEST: 让 ES8311 走外部 MCLK（I2S 已在 GPIO16 输出 6.144MHz）
    cfg.hw_gain.pa_voltage = 5.0;
    cfg.hw_gain.codec_dac_voltage = 3.3;
    cfg.pa_reverted = pa_inverted;
    codec_if_ = es8311_codec_new(&cfg);
    if (codec_if_ == nullptr) {
        ESP_LOGE(TAG, "es8311_codec_new failed");
    } else {
        ESP_LOGI(TAG, "Es8311BoardCodec ready (custom i2c ctrl)");
        esp_codec_dev_sample_info_t fs0 = {};
        fs0.bits_per_sample = 16;
        fs0.channel = 2;
        fs0.channel_mask = 0;
        fs0.sample_rate = (uint32_t)input_sample_rate_;
        fs0.mclk_multiple = 256;
        if (codec_if_->set_fs != nullptr) {
            int r0 = codec_if_->set_fs(codec_if_, &fs0);
            ESP_LOGI(TAG, "set_fs before i2s -> %d", r0);
        }
        if (codec_if_->enable != nullptr) {
            int r1 = codec_if_->enable(codec_if_, true);
            ESP_LOGI(TAG, "enable before i2s -> %d", r1);
        }
        EnableChannels();
        int rf = codec_if_->set_fs(codec_if_, &fs0);
        int re = codec_if_->enable(codec_if_, true);
        ESP_LOGI(TAG, "re-set_fs after mclk -> fs=%d en=%d", rf, re);
        uint8_t probe = 0x01;
        ESP_LOGI(TAG, "post-i2s write 0x0D -> %d", ctrl_.base.write_reg(&ctrl_.base, 0x0D, 1, &probe, 1));
        esp_codec_dev_cfg_t dev_cfg = {};
        dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN_OUT;
        dev_cfg.codec_if = codec_if_;
        dev_cfg.data_if = data_if_;
        dev_ = esp_codec_dev_new(&dev_cfg);
        if (dev_ != nullptr) {
            esp_codec_dev_sample_info_t fs = {};
            fs.bits_per_sample = 16;
            fs.channel = 2;
            fs.channel_mask = 0;
            fs.sample_rate = (uint32_t)input_sample_rate_;
            fs.mclk_multiple = 256;
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_open(dev_, &fs));
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_in_gain(dev_, input_gain_));
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_out_vol(dev_, output_volume_));
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_out_vol(dev_, 100));
            int rv = 0;
            for (uint8_t r : {0x00, 0x01, 0x09, 0x0D, 0x0E, 0x12, 0x14, 0x31, 0x32, 0x37}) {
                rv = 0;
                int e = ctrl_.base.read_reg(&ctrl_.base, r, 1, &rv, 1);
                ESP_LOGI(TAG, "dump reg 0x%02X = 0x%02X (e=%d)", r, rv, e);
            }
            ESP_LOGI(TAG, "vol setting = %d", output_volume_);
            // 1kHz 方波（立体声交织；24000/1000 = 24 采样一个周期）
            static int16_t tone[512];
            for (int i = 0; i < 256; i++) {
                int16_t v = ((i % 24) < 12) ? 16000 : -16000;
                tone[2 * i] = v;
                tone[2 * i + 1] = v;
            }
            static int16_t silence[512] = {};
            for (int burst = 0; burst < 3; burst++) {
                ESP_LOGI(TAG, "square 1kHz test start (%d/3)", burst + 1);
                for (int k = 0; k < 120; k++) {
                    esp_codec_dev_write(dev_, tone, 512 * sizeof(int16_t));
                }
                ESP_LOGI(TAG, "square 1kHz test end (%d/3)", burst + 1);
                for (int k = 0; k < 40; k++) {
                    esp_codec_dev_write(dev_, silence, 512 * sizeof(int16_t));
                }
            }
            ESP_LOGI(TAG, "dev created after i2s enable");
            static bool probe_started = false;
            if (!probe_started) {
                probe_started = true;
                xTaskCreate(MicProbeTask, "MicProbe", 4096, this, 5, nullptr);
                ESP_LOGI(TAG, "mic probe task started");
            }
        }
    }
}

Es8311BoardCodec::~Es8311BoardCodec()
{
    if (dev_ != nullptr) {
        esp_codec_dev_close(dev_);
        esp_codec_dev_delete(dev_);
        dev_ = nullptr;
    }
    audio_codec_delete_codec_if(codec_if_);
    audio_codec_delete_gpio_if(gpio_if_);
    audio_codec_delete_data_if(data_if_);
    BoardCtrlClose(&ctrl_.base);
}

void Es8311BoardCodec::CreateDuplexChannels(gpio_num_t mclk, gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din)
{
    i2s_chan_config_t chan_cfg = {};
    chan_cfg.id = XIAOZHI_I2S_PORT(I2S_NUM_0);
    chan_cfg.role = I2S_ROLE_MASTER;
    chan_cfg.dma_desc_num = AUDIO_CODEC_DMA_DESC_NUM;
    chan_cfg.dma_frame_num = AUDIO_CODEC_DMA_FRAME_NUM;
    chan_cfg.auto_clear_after_cb = true;
    chan_cfg.auto_clear_before_cb = false;
    chan_cfg.intr_priority = 0;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_handle_, &rx_handle_));

    i2s_std_config_t std_cfg = {};
    std_cfg.clk_cfg.sample_rate_hz = (uint32_t)output_sample_rate_;
    std_cfg.clk_cfg.clk_src = I2S_CLK_SRC_DEFAULT;
#if SOC_I2S_HW_VERSION_2
    std_cfg.clk_cfg.ext_clk_freq_hz = 0;
#endif
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    std_cfg.slot_cfg.data_bit_width = I2S_DATA_BIT_WIDTH_16BIT;
    std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO;
    std_cfg.slot_cfg.slot_mode = I2S_SLOT_MODE_STEREO;
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    std_cfg.slot_cfg.ws_width = I2S_DATA_BIT_WIDTH_16BIT;
    std_cfg.slot_cfg.ws_pol = false;
    std_cfg.slot_cfg.bit_shift = true;
#if SOC_I2S_HW_VERSION_2
    std_cfg.slot_cfg.left_align = true;
    std_cfg.slot_cfg.big_endian = false;
    std_cfg.slot_cfg.bit_order_lsb = false;
#endif
    std_cfg.gpio_cfg.mclk = mclk;
    std_cfg.gpio_cfg.bclk = bclk;
    std_cfg.gpio_cfg.ws = ws;
    std_cfg.gpio_cfg.dout = dout;
    std_cfg.gpio_cfg.din = din;
    std_cfg.gpio_cfg.invert_flags.mclk_inv = false;
    std_cfg.gpio_cfg.invert_flags.bclk_inv = false;
    std_cfg.gpio_cfg.invert_flags.ws_inv = false;

    std_cfg_ = std_cfg;

    
    
    ESP_LOGI(TAG, "Duplex channels created");
}

void Es8311BoardCodec::EnableChannels()
{
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_handle_, &std_cfg_));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx_handle_, &std_cfg_));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_handle_));
    ESP_ERROR_CHECK(i2s_channel_enable(rx_handle_));
    ESP_LOGI(TAG, "Duplex channels enabled");
}

void Es8311BoardCodec::UpdateDeviceState()
{
    if ((input_enabled_ || output_enabled_) && dev_ == nullptr) {
        if (codec_if_ == nullptr) {
            ESP_LOGE(TAG, "codec_if is null, skip open");
            return;
        }
        esp_codec_dev_cfg_t dev_cfg = {};
        dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN_OUT;
        dev_cfg.codec_if = codec_if_;
        dev_cfg.data_if = data_if_;
        dev_ = esp_codec_dev_new(&dev_cfg);
        if (dev_ == nullptr) {
            ESP_LOGE(TAG, "esp_codec_dev_new failed");
            return;
        }
        esp_codec_dev_sample_info_t fs = {};
        fs.bits_per_sample = 16;
        fs.channel = 2;
        fs.channel_mask = 0;
        fs.sample_rate = (uint32_t)input_sample_rate_;
        fs.mclk_multiple = 256;
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_open(dev_, &fs));
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_in_gain(dev_, input_gain_));
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_out_vol(dev_, output_volume_));
    } else if (!input_enabled_ && !output_enabled_ && dev_ != nullptr) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_close(dev_));
        esp_codec_dev_delete(dev_);
        dev_ = nullptr;
    }
    if (pa_pin_ != GPIO_NUM_NC) {
        int level = output_enabled_ ? 1 : 0;
        gpio_set_level(pa_pin_, pa_inverted_ ? !level : level);
    }
}

void Es8311BoardCodec::SetOutputVolume(int volume)
{
    std::lock_guard<std::mutex> lock(data_if_mutex_);
    if (dev_ != nullptr) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_set_out_vol(dev_, volume));
    }
    AudioCodec::SetOutputVolume(volume);
}

void Es8311BoardCodec::EnableInput(bool enable)
{
    std::lock_guard<std::mutex> lock(data_if_mutex_);
    if (enable == input_enabled_) { return; }
    AudioCodec::EnableInput(enable);
    UpdateDeviceState();
}

void Es8311BoardCodec::EnableOutput(bool enable)
{
    std::lock_guard<std::mutex> lock(data_if_mutex_);
    if (enable == output_enabled_) { return; }
    AudioCodec::EnableOutput(enable);
    UpdateDeviceState();
}

int Es8311BoardCodec::Read(int16_t *dest, int samples)
{
    if (input_enabled_ && dev_ != nullptr) {
        rx_buf_.resize(samples * 2);
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_read(dev_, (void *)rx_buf_.data(), samples * 2 * sizeof(int16_t)));
        for (int i = 0; i < samples; i++) {
            dest[i] = rx_buf_[2 * i];
        }
    }
    return samples;
}

int Es8311BoardCodec::Write(const int16_t *data, int samples)
{
    if (output_enabled_ && dev_ != nullptr) {
        tx_buf_.resize(samples * 2);
        for (int i = 0; i < samples; i++) {
            tx_buf_[2 * i] = data[i];
            tx_buf_[2 * i + 1] = data[i];
        }
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_codec_dev_write(dev_, (void *)tx_buf_.data(), samples * 2 * sizeof(int16_t)));
    }
    return samples;
}

class Esp32S3Es8311St7789Board : public WifiBoard {
private:
    Button boot_button_;
    i2c_master_bus_handle_t codec_i2c_bus_ = nullptr;

    void InitializeAudioI2c() {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port = I2C_NUM_0;
        bus_cfg.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
        bus_cfg.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
        bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        bus_cfg.flags.enable_internal_pullup = true;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &codec_i2c_bus_));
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
        static Es8311BoardCodec audio_codec(
            codec_i2c_bus_,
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
