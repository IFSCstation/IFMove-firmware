#include "bt_hid.h"

#include <string.h>

#include "config.h"
#include "hid_descriptor.h"
#include "inputs.h"
#include "rgb_led.h"

#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_bt_api.h"
#include "esp_hidd_api.h"

static const char *TAG = "bt_hid";

static volatile bool s_connected = false;

// Forward declaration
static void handle_output_report(uint8_t report_id, const uint8_t *data, uint16_t len);

static void handle_output_report(uint8_t report_id, const uint8_t *data, uint16_t len)
{
#if ENABLE_HID_BUTTON_CONFIG
    // O LED esta desligado, entao o output report 2 e usado para configurar o
    // mapa GPIO -> botao (ver config.h e tools/ifmove_map_gui.py).
    if (report_id == HID_BUTTON_CONFIG_REPORT_ID && data && len >= 3) {
        inputs_handle_config_report(data, len);
        return;
    }
#endif

    if (report_id == 2 && len >= 3 && data) {
        uint8_t r = data[0];
        uint8_t g = data[1];
        uint8_t b = data[2];
        rgb_led_set(r, g, b);
        ESP_LOGI(TAG, "RGB LED set: R=%d G=%d B=%d", r, g, b);
    } else {
        ESP_LOGW(TAG, "Output report ignored (wrong id/len): id=%d len=%d", report_id, len);
    }
}

static esp_hidd_app_param_t s_app_param = {
    .name = DEVICE_NAME,
    .description = DEVICE_DESCRIPTION,
    .provider = DEVICE_PROVIDER,
    .subclass = 0x08, // gamepad
};

static esp_hidd_qos_param_t s_qos_in = {0};
static esp_hidd_qos_param_t s_qos_out = {0};

// ---------------------------------------------------------------------------
// Potencia de transmissao (ver BT_TX_POWER_* em config.h)
// ---------------------------------------------------------------------------
static void apply_tx_power(void)
{
    esp_err_t err = esp_bredr_tx_power_set(BT_TX_POWER_MIN, BT_TX_POWER_MAX);
    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "Potencia BT aplicada (min=%d max=%d)", BT_TX_POWER_MIN, BT_TX_POWER_MAX);
    }
    else
    {
        ESP_LOGW(TAG, "Falha ao ajustar potencia BT: %s", esp_err_to_name(err));
    }
}

// ---------------------------------------------------------------------------
// Callback do HID Device
// ---------------------------------------------------------------------------
static void hidd_cb(esp_hidd_cb_event_t event, esp_hidd_cb_param_t *param)
{
    switch (event)
    {
    case ESP_HIDD_INIT_EVT:
        ESP_LOGI(TAG, "HIDD init status=%d", param->init.status);
        if (param->init.status == ESP_HIDD_SUCCESS)
        {
            esp_bt_hid_device_register_app(&s_app_param, &s_qos_in, &s_qos_out);
        }
        break;

    case ESP_HIDD_REGISTER_APP_EVT:
        ESP_LOGI(TAG, "register_app status=%d in_use=%d",
                 param->register_app.status, param->register_app.in_use);
        if (param->register_app.status == ESP_HIDD_SUCCESS)
        {
            esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
            // Se ja existe um host pareado, tenta reconectar nele
            if (param->register_app.in_use)
            {
                static const uint8_t zero_addr[6] = {0};
                if (memcmp(param->register_app.bd_addr, zero_addr, sizeof(zero_addr)) != 0)
                {
                    esp_bt_hid_device_connect(param->register_app.bd_addr);
                }
            }
        }
        break;

    case ESP_HIDD_OPEN_EVT:
        ESP_LOGI(TAG, "OPEN conn_status=%d status=%d",
                 param->open.conn_status, param->open.status);
        if (param->open.conn_status == ESP_HIDD_CONN_STATE_CONNECTED)
        {
            s_connected = true;
            ESP_LOGI(TAG, ">>> CONECTOU");
            apply_tx_power(); // reaplica apos a conexao existir
            rgb_led_set_connected(true);
        }
        break;

    case ESP_HIDD_CLOSE_EVT:
        ESP_LOGI(TAG, "CLOSE conn_status=%d status=%d",
                 param->close.conn_status, param->close.status);
        if (param->close.conn_status == ESP_HIDD_CONN_STATE_DISCONNECTED)
        {
            s_connected = false;
            ESP_LOGW(TAG, ">>> DESCONECTOU");
            esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
            rgb_led_set_connected(false);
        }
        break;

    case ESP_HIDD_SEND_REPORT_EVT:
        if (param->send_report.status != ESP_HIDD_SUCCESS)
        {
            ESP_LOGW(TAG, "send_report status=%d", param->send_report.status);
        }
        break;

    case ESP_HIDD_GET_REPORT_EVT:
    {
        // O host pediu um report; respondemos com neutro
        gamepad_report_t r;
        gp_report_init(&r);
        esp_bt_hid_device_send_report(ESP_HIDD_REPORT_TYPE_INPUT, GP_REPORT_ID,
                                      sizeof(r), (uint8_t *)&r);
        break;
    }

    case ESP_HIDD_SET_REPORT_EVT:
    {
        // Host enviou um Output Report via control channel (ex: RGB LED)
        // param->set_report.report_type: ESP_HIDD_REPORT_TYPE_OUTPUT (1)
        // param->set_report.report_id: nosso Report ID (2 para RGB)
        // param->set_report.len: tamanho dos dados
        // param->set_report.data: ponteiro para payload (R, G, B)
        ESP_LOGI(TAG, "SET_REPORT received: type=%d id=%d len=%d",
                 param->set_report.report_type,
                 param->set_report.report_id,
                 param->set_report.len);
        if (param->set_report.len > 0) {
            ESP_LOG_BUFFER_HEXDUMP(TAG, param->set_report.data, param->set_report.len, ESP_LOG_INFO);
        }
        handle_output_report(param->set_report.report_id, param->set_report.data, param->set_report.len);
        break;
    }

    case ESP_HIDD_INTR_DATA_EVT:
    {
        // Host enviou dados no canal de interrupção (output report no interrupt channel)
        // param->intr_data.report_id, param->intr_data.data, param->intr_data.len
        ESP_LOGI(TAG, "INTR_DATA received: id=%d len=%d",
                 param->intr_data.report_id, param->intr_data.len);
        if (param->intr_data.len > 0) {
            ESP_LOG_BUFFER_HEXDUMP(TAG, param->intr_data.data, param->intr_data.len, ESP_LOG_INFO);
        }
        handle_output_report(param->intr_data.report_id, param->intr_data.data, param->intr_data.len);
        break;
    }

    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Callback do GAP (pareamento SSP "Just Works")
// ---------------------------------------------------------------------------
static void gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event)
    {
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS)
        {
            ESP_LOGI(TAG, "Pareado com: %s", param->auth_cmpl.device_name);
        }
        else
        {
            ESP_LOGE(TAG, "Falha no pareamento, status=%d", param->auth_cmpl.stat);
        }
        break;

    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;

    case ESP_BT_GAP_PIN_REQ_EVT:
    {
        // Hosts que usam pareamento legado
        esp_bt_pin_code_t pin = {'0', '0', '0', '0'};
        esp_bt_gap_pin_reply(param->pin_req.bda, true, 4, pin);
        break;
    }

    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// API publica
// ---------------------------------------------------------------------------
void bt_hid_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    s_app_param.desc_list = (uint8_t *)gp_hid_descriptor;
    s_app_param.desc_list_len = (int)gp_hid_descriptor_len;

    // Libera a memoria do BLE: usamos somente Classic
    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));
    apply_tx_power();
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_set_device_name(DEVICE_NAME));

    // Class of Device: Peripheral / Gamepad
    esp_bt_cod_t cod = {0};
    cod.major = ESP_BT_COD_MAJOR_DEV_PERIPHERAL;
    cod.minor = 0x02; // gamepad
    esp_bt_gap_set_cod(cod, ESP_BT_SET_COD_MAJOR_MINOR);

    // Pareamento "Just Works"
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof(iocap));

    ESP_ERROR_CHECK(esp_bt_gap_register_callback(gap_cb));
    ESP_ERROR_CHECK(esp_bt_hid_device_register_callback(hidd_cb));
    ESP_ERROR_CHECK(esp_bt_hid_device_init());

    ESP_LOGI(TAG, "BT Classic HID iniciado. Procure por \"%s\".", DEVICE_NAME);
}

bool bt_hid_is_connected(void)
{
    return s_connected;
}

void bt_hid_send_report(const gamepad_report_t *r)
{
    if (!s_connected)
    {
        return;
    }
    gamepad_report_t copy = *r;
    esp_bt_hid_device_send_report(ESP_HIDD_REPORT_TYPE_INTRDATA, GP_REPORT_ID,
                                  sizeof(copy), (uint8_t *)&copy);
}