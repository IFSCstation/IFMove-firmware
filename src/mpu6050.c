// Driver do MPU6050 (acelerometro + giroscopio) usando o driver I2C mestre do
// ESP-IDF. Le o giroscopio a cada relatorio HID e alimenta os eixos de
// movimento (Rx/Ry/Slider) do gamepad.

#include "mpu6050.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "mpu6050";

// ---------------------------------------------------------------------------
// Registradores (RM-MPU-6000A)
// ---------------------------------------------------------------------------
#define REG_SMPLRT_DIV   0x19
#define REG_CONFIG       0x1A
#define REG_GYRO_CONFIG  0x1B
#define REG_ACCEL_CONFIG 0x1C
#define REG_ACCEL_XOUT_H 0x3B
#define REG_GYRO_XOUT_H  0x43
#define REG_PWR_MGMT_1   0x6B
#define REG_WHO_AM_I     0x75

#define MPU6050_WHO_AM_I_VAL 0x68

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------
static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static bool s_present = false;

// ---------------------------------------------------------------------------
// Acesso ao barramento
// ---------------------------------------------------------------------------
static esp_err_t write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 100);
}

static esp_err_t read_regs(uint8_t reg, uint8_t *dst, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, dst, len, 100);
}

// Lista os dispositivos presentes no barramento (diagnostico no boot).
static void scan_bus(void)
{
    int found = 0;
    ESP_LOGI(TAG, "Procurando dispositivos I2C (SDA=%d, SCL=%d)...",
             MPU6050_SDA_GPIO, MPU6050_SCL_GPIO);
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(s_bus, addr, 20) == ESP_OK) {
            ESP_LOGI(TAG, "  dispositivo I2C em 0x%02X", addr);
            found++;
        }
    }
    if (found == 0) {
        ESP_LOGW(TAG, "  nenhum dispositivo I2C encontrado");
    }
}

// Converte o giroscopio cru (LSB) para a faixa do eixo HID. O fundo de escala
// (+-MPU6050_GYRO_FS_DPS) corresponde a +-32767.
static int16_t gyro_raw_to_hid(int16_t raw, int sign)
{
    float dps = (float)(raw * sign) / MPU6050_GYRO_SENS;
    float v = dps / MPU6050_GYRO_FS_DPS * 32767.0f;

    if (v > 32767.0f) v = 32767.0f;
    if (v < -32767.0f) v = -32767.0f;
    if (v > -MPU6050_GYRO_DEADZONE && v < MPU6050_GYRO_DEADZONE) {
        return 0;
    }
    return (int16_t)v;
}

static int16_t be16(const uint8_t *p)
{
    return (int16_t)((uint16_t)p[0] << 8 | (uint16_t)p[1]);
}

// ---------------------------------------------------------------------------
// API publica
// ---------------------------------------------------------------------------
bool mpu6050_init(void)
{
    if (s_present) {
        return true;
    }

    if (s_bus == NULL) {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = -1, // deixa o driver escolher a porta
            .sda_io_num = MPU6050_SDA_GPIO,
            .scl_io_num = MPU6050_SCL_GPIO,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "i2c_new_master_bus: %s", esp_err_to_name(err));
            return false;
        }
        scan_bus();
    }

    // Testa o endereco padrao e depois o alternativo (AD0 em 3V3).
    static const uint8_t candidates[] = {MPU6050_ADDR, 0x69};
    uint8_t addr = 0;
    for (size_t i = 0; i < sizeof(candidates); i++) {
        if (i2c_master_probe(s_bus, candidates[i], 50) == ESP_OK) {
            addr = candidates[i];
            break;
        }
    }
    if (addr == 0) {
        ESP_LOGW(TAG, "MPU6050 nao encontrado em 0x%02X/0x69", MPU6050_ADDR);
        return false;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = MPU6050_I2C_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_master_bus_add_device: %s", esp_err_to_name(err));
        return false;
    }

    uint8_t who = 0;
    if (read_regs(REG_WHO_AM_I, &who, 1) != ESP_OK || who != MPU6050_WHO_AM_I_VAL) {
        ESP_LOGW(TAG, "WHO_AM_I inesperado em 0x%02X: 0x%02X", addr, who);
        return false;
    }

    // Reset e configuracao basica.
    write_reg(REG_PWR_MGMT_1, 0x80); // reset
    vTaskDelay(pdMS_TO_TICKS(100));
    write_reg(REG_PWR_MGMT_1, 0x01); // acorda, clock do giroscopio X
    write_reg(REG_SMPLRT_DIV, 0x00); // 1 kHz
    write_reg(REG_CONFIG, 0x03);     // DLPF: ~44 Hz (accel) / 42 Hz (gyro)
    write_reg(REG_GYRO_CONFIG, MPU6050_GYRO_FS_BITS);
    write_reg(REG_ACCEL_CONFIG, MPU6050_ACCEL_FS_BITS);
    vTaskDelay(pdMS_TO_TICKS(50));

    s_present = true;
    ESP_LOGI(TAG, "MPU6050 pronto em 0x%02X (giro +-%.0f graus/s)",
             addr, MPU6050_GYRO_FS_DPS);
    return true;
}

bool mpu6050_present(void)
{
    return s_present;
}

bool mpu6050_read_gyro(int16_t *gx, int16_t *gy, int16_t *gz)
{
    if (!s_present) {
        return false;
    }

    uint8_t b[6];
    if (read_regs(REG_GYRO_XOUT_H, b, sizeof(b)) != ESP_OK) {
        return false;
    }

    *gx = gyro_raw_to_hid(be16(&b[0]), MPU6050_GYRO_SIGN_X);
    *gy = gyro_raw_to_hid(be16(&b[2]), MPU6050_GYRO_SIGN_Y);
    *gz = gyro_raw_to_hid(be16(&b[4]), MPU6050_GYRO_SIGN_Z);
    return true;
}

bool mpu6050_read_accel(float *ax, float *ay, float *az)
{
    if (!s_present) {
        return false;
    }

    uint8_t b[6];
    if (read_regs(REG_ACCEL_XOUT_H, b, sizeof(b)) != ESP_OK) {
        return false;
    }

    *ax = (float)be16(&b[0]) / MPU6050_ACCEL_SENS;
    *ay = (float)be16(&b[2]) / MPU6050_ACCEL_SENS;
    *az = (float)be16(&b[4]) / MPU6050_ACCEL_SENS;
    return true;
}
