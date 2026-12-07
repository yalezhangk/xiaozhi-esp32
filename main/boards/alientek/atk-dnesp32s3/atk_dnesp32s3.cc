#include "application.h"
#include "button.h"
#include "codecs/es8388_audio_codec.h"
#include "config.h"
#include "display/lcd_display.h"
#include "esp_video.h"
#include "i2c_device.h"
#include "led/single_led.h"
#include "mcp_server.h"
#include "qrcodegen.h"
#include "wifi_board.h"

#include <driver/i2c_master.h>
#include <driver/spi_common.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <array>
#include <cstdio>

#define TAG "atk_dnesp32s3"

namespace {

constexpr char kNameplateUrl[] = "http://106.15.190.13:8080/nameplate/index.html?cabinet=AH%02d";

class NameplateDisplay : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;

    static constexpr int kQrSize = 216;

    void SetupUI() override {
        SpiLcdDisplay::SetupUI();
        DisplayLockGuard lock(this);
        if (!lock || nameplate_overlay_ != nullptr) {
            return;
        }

        nameplate_overlay_ = lv_obj_create(lv_screen_active());
        lv_obj_set_size(nameplate_overlay_, width_, height_);
        lv_obj_set_pos(nameplate_overlay_, 0, 0);
        lv_obj_set_style_radius(nameplate_overlay_, 0, 0);
        lv_obj_set_style_border_width(nameplate_overlay_, 0, 0);
        lv_obj_set_style_pad_all(nameplate_overlay_, 0, 0);
        lv_obj_set_style_bg_color(nameplate_overlay_, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(nameplate_overlay_, LV_OPA_COVER, 0);

        qr_ = lv_canvas_create(nameplate_overlay_);
        lv_canvas_set_buffer(qr_, qr_buffer_.data(), kQrSize, kQrSize, LV_COLOR_FORMAT_I1);
        lv_canvas_set_palette(qr_, 0, lv_color_to_32(lv_color_white(), LV_OPA_COVER));
        lv_canvas_set_palette(qr_, 1, lv_color_to_32(lv_color_black(), LV_OPA_COVER));
        lv_obj_set_pos(qr_, 4, 12);

        cabinet_id_ = lv_label_create(nameplate_overlay_);
        lv_obj_set_pos(cabinet_id_, 228, 48);
        lv_obj_set_width(cabinet_id_, 84);
        lv_obj_set_style_text_color(cabinet_id_, lv_color_black(), 0);
        lv_obj_set_style_text_align(cabinet_id_, LV_TEXT_ALIGN_CENTER, 0);

        lv_obj_t* hint = lv_label_create(nameplate_overlay_);
        lv_obj_set_pos(hint, 228, 126);
        lv_obj_set_width(hint, 84);
        lv_obj_set_style_text_color(hint, lv_color_black(), 0);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(hint, "SCAN QR\n\nHOLD BOOT\nTO CLOSE");
        lv_obj_add_flag(nameplate_overlay_, LV_OBJ_FLAG_HIDDEN);
    }

    bool ShowNameplate(int cabinet_number) {
        if (cabinet_number < 1 || cabinet_number > 10) {
            return false;
        }
        char id[5];
        std::snprintf(id, sizeof(id), "AH%02d", cabinet_number);
        char content[sizeof(kNameplateUrl) + 1];
        int length = std::snprintf(content, sizeof(content), kNameplateUrl, cabinet_number);
        if (length < 0 || length >= static_cast<int>(sizeof(content))) {
            return false;
        }

        constexpr int kMaxVersion = 15;
        uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
        uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
        if (!qrcodegen_encodeText(content, temp, code, qrcodegen_Ecc_MEDIUM, 1, kMaxVersion,
                                  qrcodegen_Mask_AUTO, true)) {
            return false;
        }

        const int modules = qrcodegen_getSize(code);
        const int scale = kQrSize / (modules + 8);
        if (scale < 2) {
            return false;
        }
        const int origin = (kQrSize - modules * scale) / 2;

        DisplayLockGuard lock(this);
        if (!lock || qr_ == nullptr) {
            return false;
        }
        lv_canvas_fill_bg(qr_, lv_color_black(), LV_OPA_COVER);
        for (int y = 0; y < modules; ++y) {
            for (int x = 0; x < modules; ++x) {
                if (!qrcodegen_getModule(code, x, y)) {
                    continue;
                }
                for (int dy = 0; dy < scale; ++dy) {
                    for (int dx = 0; dx < scale; ++dx) {
                        lv_canvas_set_px(qr_, origin + x * scale + dx, origin + y * scale + dy,
                                         lv_color_hex(1), LV_OPA_COVER);
                    }
                }
            }
        }
        lv_label_set_text(cabinet_id_, id);
        lv_obj_remove_flag(nameplate_overlay_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(nameplate_overlay_);
        return true;
    }

    void HideNameplate() {
        DisplayLockGuard lock(this);
        if (lock && nameplate_overlay_ != nullptr) {
            lv_obj_add_flag(nameplate_overlay_, LV_OBJ_FLAG_HIDDEN);
        }
    }

private:
    lv_obj_t* nameplate_overlay_ = nullptr;
    lv_obj_t* qr_ = nullptr;
    lv_obj_t* cabinet_id_ = nullptr;
    std::array<uint8_t, 8 + (kQrSize / 8) * kQrSize> qr_buffer_{};
};

}  // namespace

class XL9555 : public I2cDevice {
public:
    XL9555(i2c_master_bus_handle_t i2c_bus, uint8_t addr) : I2cDevice(i2c_bus, addr) {
        WriteReg(0x06, 0x03);
        WriteReg(0x07, 0xF0);
    }

    void SetOutputState(uint8_t bit, uint8_t level) {
        uint16_t data;
        int index = bit;

        if (bit < 8) {
            data = ReadReg(0x02);
        } else {
            data = ReadReg(0x03);
            index -= 8;
        }

        data = (data & ~(1 << index)) | (level << index);

        if (bit < 8) {
            WriteReg(0x02, data);
        } else {
            WriteReg(0x03, data);
        }
    }
};

class atk_dnesp32s3 : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    Button boot_button_;
    NameplateDisplay* display_;
    XL9555* xl9555_;
    EspVideo* camera_;

    void InitializeI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = (i2c_port_t)I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));

        // Initialize XL9555
        xl9555_ = new XL9555(i2c_bus_, 0x20);
    }

    // Initialize spi peripheral
    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = LCD_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = LCD_SCLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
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
        boot_button_.OnLongPress([this]() {
            Application::GetInstance().Schedule([this]() { display_->HideNameplate(); });
        });
    }

    void InitializeTools() {
        McpServer::GetInstance().AddTool(
            "self.nameplate.show_qr",
            "When the user asks to see the nameplate of switchgear cabinet 1 to 10, call this "
            "tool with its number. Show a QR code linking to the nameplate page on this "
            "device's screen. Cabinet numbers match the POI-MV switchgear. Do not use "
            "this tool for alarms or live operating values.",
            PropertyList({Property("cabinet_number", kPropertyTypeInteger, 1, 10)}),
            [this](const PropertyList& properties) -> ToolResult {
                int number = properties["cabinet_number"].value<int>();
                if (!display_->ShowNameplate(number)) {
                    return std::unexpected("Failed to display nameplate QR code");
                }
                return true;
            });
    }

    void InitializeSt7789Display() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        ESP_LOGD(TAG, "Install panel IO");
        // 液晶屏控制IO初始化
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = LCD_CS_PIN;
        io_config.dc_gpio_num = LCD_DC_PIN;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 20 * 1000 * 1000;
        io_config.trans_queue_depth = 7;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io);

        // 初始化液晶屏驱动芯片ST7789
        ESP_LOGD(TAG, "Install LCD driver");
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        panel_config.data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel);
        
        esp_lcd_panel_reset(panel);
        xl9555_->SetOutputState(8, 1);
        xl9555_->SetOutputState(2, 0);

        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY); 
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        display_ = new NameplateDisplay(panel_io, panel,
                                    DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    // 初始化摄像头：ov2640；
    // 根据正点原子官方示例参数
    void InitializeCamera() {
        xl9555_->SetOutputState(OV_PWDN_IO, 0); // PWDN=低 (上电)
        xl9555_->SetOutputState(OV_RESET_IO, 0); // 确保复位
        vTaskDelay(pdMS_TO_TICKS(50));           // 延长复位保持时间
        xl9555_->SetOutputState(OV_RESET_IO, 1); // 释放复位
        vTaskDelay(pdMS_TO_TICKS(50));           // 延长 50ms

        static esp_cam_ctlr_dvp_pin_config_t dvp_pin_config = {
            .data_width = CAM_CTLR_DATA_WIDTH_8,
            .data_io = {
                [0] = CAM_PIN_D0,
                [1] = CAM_PIN_D1,
                [2] = CAM_PIN_D2,
                [3] = CAM_PIN_D3,
                [4] = CAM_PIN_D4,
                [5] = CAM_PIN_D5,
                [6] = CAM_PIN_D6,
                [7] = CAM_PIN_D7,
            },
            .vsync_io = CAM_PIN_VSYNC,
            .de_io = CAM_PIN_HREF,
            .pclk_io = CAM_PIN_PCLK,
            .xclk_io = CAM_PIN_XCLK,
        };

        esp_video_init_sccb_config_t sccb_config = {
            .init_sccb = true,
            .i2c_config = {
                .port = 1,
                .scl_pin = CAM_PIN_SIOC,
                .sda_pin = CAM_PIN_SIOD,
            },
            .freq = 100000,
        };

        esp_video_init_dvp_config_t dvp_config = {
            .sccb_config = sccb_config,
            .reset_pin = CAM_PIN_RESET,   // 实际由 XL9555 控制
            .pwdn_pin = CAM_PIN_PWDN,     // 实际由 XL9555 控制
            .dvp_pin = dvp_pin_config,
            .xclk_freq = 20000000,
        };

        esp_video_init_config_t video_config = {
            .dvp = &dvp_config,
        };

        camera_ = new EspVideo(video_config);
    }

public:
    atk_dnesp32s3() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializeI2c();
        InitializeSpi();
        InitializeSt7789Display();
        InitializeButtons();
        InitializeTools();
        InitializeCamera();
    }

    virtual Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static Es8388AudioCodec audio_codec(
            i2c_bus_, 
            I2C_NUM_0, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            GPIO_NUM_NC, 
            AUDIO_CODEC_ES8388_ADDR
        );
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
    
    virtual Camera* GetCamera() override {
        return camera_;
    }
};

DECLARE_BOARD(atk_dnesp32s3);
