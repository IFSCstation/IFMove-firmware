// OTA por Bluetooth Classic (SPP) para o IFMove.
//
// O servico SPP recebe a imagem do firmware em frames binarios e grava na
// particao OTA inativa com esp_ota_write(). Ao final o bootloader e apontado
// para a nova particao e o dispositivo reinicia.
//
// Fluxo:
//   1. Cliente conecta no servico SPP "IFMove OTA" (canal RFCOMM OTA_SPP_SCN).
//   2. BEGIN  -> tamanho + SHA-256 da imagem (esp_ota_begin).
//   3. DATA*  -> bytes da imagem; cada frame recebe um STATUS de ACK.
//   4. END    -> valida SHA-256 + esp_ota_end + esp_ota_set_boot_partition.
//   5. Reinicia na nova imagem; ela so e confirmada em app_main() (rollback).
//
// O protocolo esta documentado em src/bt_ota.h e implementado no PC em
// tools/ota_spp.py.

#include "bt_ota.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "esp_spp_api.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "psa/crypto.h"

#include "config.h"
#include "rgb_led.h"

static const char *TAG = "bt_ota";

// ---------------------------------------------------------------------------
// Protocolo
// ---------------------------------------------------------------------------
#define OTA_SERVER_NAME      "IFMove OTA"
#define OTA_RX_BUFFER_SIZE   8192
#define OTA_MAX_CHUNK        4096
#define OTA_HEADER_LEN       11

static const uint8_t OTA_MAGIC[4] = {'I', 'F', 'O', 'A'};

enum ota_frame_type {
    OTA_FRAME_BEGIN  = 1,
    OTA_FRAME_DATA   = 2,
    OTA_FRAME_END    = 3,
    OTA_FRAME_ABORT  = 4,
    OTA_FRAME_STATUS = 0x81, // resposta do dispositivo
};

enum ota_status {
    OTA_STATUS_OK          = 0,
    OTA_STATUS_BAD_FRAME   = 1,
    OTA_STATUS_BAD_STATE   = 2,
    OTA_STATUS_NO_PARTITION = 3,
    OTA_STATUS_FLASH_ERROR = 4,
    OTA_STATUS_VERIFY_ERROR = 5,
    OTA_STATUS_TOO_BIG     = 6,
    OTA_STATUS_ABORTED     = 7,
};

#define OTA_MIN_IMAGE_SIZE   (64 * 1024)
#define OTA_MAX_MSG_LEN      48

typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_RECEIVING,
} ota_state_t;

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------
static StreamBufferHandle_t s_rx;
static SemaphoreHandle_t s_tx_done;

static volatile bool s_conn = false;
static volatile uint32_t s_conn_handle = 0;
static volatile bool s_active = false;
static volatile bool s_led_rainbow = false;

static ota_state_t s_state = OTA_STATE_IDLE;
static esp_ota_handle_t s_ota_handle = 0;
static const esp_partition_t *s_partition = NULL;
static uint32_t s_image_size = 0;
static uint32_t s_received = 0;
static uint8_t s_expected_sha[32];
static psa_hash_operation_t s_hash_op;
static bool s_hash_active = false;

// Buffer do frame. Fica no .bss para nao estourar a pilha da task.
static uint8_t s_payload[OTA_MAX_CHUNK];

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static inline uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void reset_session(void)
{
    if (s_hash_active) {
        psa_hash_abort(&s_hash_op);
        s_hash_active = false;
    }
    s_ota_handle = 0;
    s_partition = NULL;
    s_image_size = 0;
    s_received = 0;
    s_state = OTA_STATE_IDLE;
    s_active = false;
    s_led_rainbow = false;
    xStreamBufferReset(s_rx);
}

// ---------------------------------------------------------------------------
// Indicacao no LED
// ---------------------------------------------------------------------------
// Converte HSV (h, s, v em 0-255) para RGB.
static void hsv_to_rgb(uint8_t h, uint8_t s, uint8_t v,
                       uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t region = (uint8_t)(h / 43);
    uint8_t remainder = (uint8_t)((h - region * 43) * 6);
    uint8_t p = (uint8_t)((v * (255 - s)) >> 8);
    uint8_t q = (uint8_t)((v * (255 - ((s * remainder) >> 8))) >> 8);
    uint8_t t = (uint8_t)((v * (255 - ((s * (255 - remainder)) >> 8))) >> 8);

    switch (region) {
    case 0:  *r = v; *g = t; *b = p; break;
    case 1:  *r = q; *g = v; *b = p; break;
    case 2:  *r = p; *g = v; *b = t; break;
    case 3:  *r = p; *g = q; *b = v; break;
    case 4:  *r = t; *g = p; *b = v; break;
    default: *r = v; *g = p; *b = q; break;
    }
}

// Enquanto s_led_rainbow estiver ativo, percorre o circulo de matizes.
static void ota_led_task(void *arg)
{
    (void)arg;
    uint8_t hue = 0;

    for (;;) {
        if (!s_led_rainbow) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        uint8_t r, g, b;
        hsv_to_rgb(hue, 255, OTA_LED_RAINBOW_VALUE, &r, &g, &b);
        rgb_led_set(r, g, b);

        hue = (uint8_t)(hue + OTA_LED_RAINBOW_STEP);
        vTaskDelay(pdMS_TO_TICKS(OTA_LED_RAINBOW_MS));
    }
}

// Para a animacao e espera a task sair de um passo em andamento, para nao
// sobrescrever a cor final (verde/vermelho) logo em seguida.
static void ota_led_finish(uint8_t r, uint8_t g, uint8_t b)
{
    s_led_rainbow = false;
    vTaskDelay(pdMS_TO_TICKS(OTA_LED_RAINBOW_MS + 20));
    rgb_led_set(r, g, b);
}

static void abort_session(const char *why)
{
    if (s_state == OTA_STATE_RECEIVING) {
        ESP_LOGW(TAG, "OTA abortada: %s", why ? why : "?");
        if (s_ota_handle != 0) {
            esp_ota_abort(s_ota_handle);
        }
        ota_led_finish(255, 0, 0);
    }
    reset_session();
}

// Envia um frame STATUS. Retorna false se nao houver conexao.
static bool send_status(uint8_t code, const char *msg)
{
    if (!s_conn) {
        return false;
    }

    uint8_t buf[OTA_HEADER_LEN + 1 + OTA_MAX_MSG_LEN];
    size_t msg_len = msg ? strlen(msg) : 0;
    if (msg_len > OTA_MAX_MSG_LEN) {
        msg_len = OTA_MAX_MSG_LEN;
    }
    size_t payload_len = 1 + msg_len;

    memcpy(buf, OTA_MAGIC, sizeof(OTA_MAGIC));
    buf[4] = OTA_FRAME_STATUS;
    buf[5] = (uint8_t)(payload_len & 0xff);
    buf[6] = (uint8_t)((payload_len >> 8) & 0xff);
    buf[OTA_HEADER_LEN] = code;
    if (msg_len) {
        memcpy(&buf[OTA_HEADER_LEN + 1], msg, msg_len);
    }
    wr32(&buf[7], esp_rom_crc32_le(0, &buf[OTA_HEADER_LEN], payload_len));

    xSemaphoreTake(s_tx_done, 0); // descarta conclusoes antigas
    esp_err_t err = esp_spp_write(s_conn_handle, (int)(OTA_HEADER_LEN + payload_len), buf);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_spp_write falhou: %s", esp_err_to_name(err));
        return false;
    }
    xSemaphoreTake(s_tx_done, pdMS_TO_TICKS(2000));
    return true;
}

// Le exatamente n bytes do buffer de recepcao. Retorna ESP_ERR_INVALID_STATE
// quando a conexao cai.
static esp_err_t read_exact(uint8_t *dst, size_t n, TickType_t timeout)
{
    size_t got = 0;
    while (got < n) {
        if (!s_conn) {
            return ESP_ERR_INVALID_STATE;
        }
        size_t r = xStreamBufferReceive(s_rx, dst + got, n - got, timeout);
        if (r == 0) {
            return ESP_ERR_TIMEOUT;
        }
        got += r;
    }
    return ESP_OK;
}

// ---------------------------------------------------------------------------
// Handlers dos frames
// ---------------------------------------------------------------------------
static void handle_begin(const uint8_t *data, uint16_t len)
{
    if (s_state == OTA_STATE_RECEIVING) {
        send_status(OTA_STATUS_BAD_STATE, "ja recebendo");
        return;
    }
    if (len != 36) {
        send_status(OTA_STATUS_BAD_FRAME, "begin invalido");
        return;
    }

    uint32_t size = rd32(data);
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (part == NULL) {
        send_status(OTA_STATUS_NO_PARTITION, "sem particao ota");
        return;
    }
    if (size < OTA_MIN_IMAGE_SIZE || size > part->size) {
        ESP_LOGW(TAG, "Tamanho invalido: %u (particao %s = %u)",
                 (unsigned)size, part->label, (unsigned)part->size);
        send_status(OTA_STATUS_TOO_BIG, "tamanho invalido");
        return;
    }

    esp_ota_handle_t handle;
    // Escrita sequencial: as setores sao apagados conforme os dados chegam.
    // Isso evita um apagamento longo (varios segundos) logo no inicio, que
    // poderia derrubar o link Bluetooth por supervision timeout.
    esp_err_t err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        send_status(OTA_STATUS_FLASH_ERROR, esp_err_to_name(err));
        return;
    }

    memset(&s_hash_op, 0, sizeof(s_hash_op));
    if (psa_hash_setup(&s_hash_op, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        ESP_LOGE(TAG, "Falha ao iniciar SHA-256");
        esp_ota_abort(handle);
        send_status(OTA_STATUS_FLASH_ERROR, "sha init");
        return;
    }

    s_hash_active = true;
    memcpy(s_expected_sha, &data[4], sizeof(s_expected_sha));
    s_partition = part;
    s_ota_handle = handle;
    s_image_size = size;
    s_received = 0;
    s_state = OTA_STATE_RECEIVING;
    s_active = true;
    s_led_rainbow = true; // arco-iris enquanto recebe a imagem

    ESP_LOGI(TAG, "OTA iniciada: %u bytes -> particao %s",
             (unsigned)size, part->label);
    send_status(OTA_STATUS_OK, "pronto");
}

static void handle_data(const uint8_t *data, uint16_t len)
{
    if (s_state != OTA_STATE_RECEIVING) {
        send_status(OTA_STATUS_BAD_STATE, "nao iniciado");
        return;
    }
    if ((uint64_t)s_received + len > s_image_size) {
        send_status(OTA_STATUS_TOO_BIG, "excedeu tamanho");
        abort_session("dados excederam o tamanho");
        return;
    }
    if (len > 0) {
        esp_err_t err = esp_ota_write(s_ota_handle, data, len);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
            send_status(OTA_STATUS_FLASH_ERROR, esp_err_to_name(err));
            abort_session("erro de escrita na flash");
            return;
        }
        if (psa_hash_update(&s_hash_op, data, len) != PSA_SUCCESS) {
            send_status(OTA_STATUS_FLASH_ERROR, "sha update");
            abort_session("erro no sha256");
            return;
        }
        s_received += len;
    }
    send_status(OTA_STATUS_OK, NULL);
}

static void handle_end(void)
{
    if (s_state != OTA_STATE_RECEIVING) {
        send_status(OTA_STATUS_BAD_STATE, "nao iniciado");
        return;
    }
    if (s_received != s_image_size) {
        ESP_LOGW(TAG, "Tamanho recebido %u != %u",
                 (unsigned)s_received, (unsigned)s_image_size);
        send_status(OTA_STATUS_BAD_STATE, "tamanho incompleto");
        abort_session("tamanho incompleto");
        return;
    }

    uint8_t digest[32];
    size_t digest_len = 0;
    psa_status_t psa_status = psa_hash_finish(&s_hash_op, digest, sizeof(digest), &digest_len);
    s_hash_active = false;

    if (psa_status != PSA_SUCCESS || digest_len != sizeof(digest) ||
        memcmp(digest, s_expected_sha, sizeof(digest)) != 0) {
        ESP_LOGE(TAG, "SHA-256 nao confere");
        send_status(OTA_STATUS_VERIFY_ERROR, "sha256 nao confere");
        abort_session("sha256 nao confere");
        return;
    }

    esp_ota_handle_t handle = s_ota_handle;
    s_ota_handle = 0; // esp_ota_end sempre libera o handle
    esp_err_t err = esp_ota_end(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
        send_status(OTA_STATUS_VERIFY_ERROR, esp_err_to_name(err));
        abort_session("imagem invalida");
        return;
    }

    err = esp_ota_set_boot_partition(s_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition: %s", esp_err_to_name(err));
        send_status(OTA_STATUS_FLASH_ERROR, esp_err_to_name(err));
        abort_session("falha ao definir boot");
        return;
    }

    ESP_LOGI(TAG, "OTA concluida (%u bytes). Reiniciando...",
             (unsigned)s_image_size);
    ota_led_finish(0, 255, 0); // verde: sucesso

    const char *part_label = s_partition->label;
    ESP_LOGI(TAG, "Proxima inicializacao: %s", part_label);
    send_status(OTA_STATUS_OK, "reiniciando");

    reset_session();
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
}

static void handle_frame(uint8_t type, const uint8_t *data, uint16_t len)
{
    switch (type) {
    case OTA_FRAME_BEGIN:
        handle_begin(data, len);
        break;
    case OTA_FRAME_DATA:
        handle_data(data, len);
        break;
    case OTA_FRAME_END:
        handle_end();
        break;
    case OTA_FRAME_ABORT:
        if (s_state == OTA_STATE_RECEIVING) {
            abort_session("cancelada pelo cliente");
        }
        send_status(OTA_STATUS_OK, "abortada");
        break;
    default:
        ESP_LOGW(TAG, "Frame desconhecido: %u", type);
        send_status(OTA_STATUS_BAD_FRAME, "tipo desconhecido");
        break;
    }
}

// ---------------------------------------------------------------------------
// Task de OTA
// ---------------------------------------------------------------------------
static void ota_task(void *arg)
{
    (void)arg;
    bool was_conn = false;

    for (;;) {
        if (!s_conn) {
            if (was_conn) {
                abort_session("desconectado");
                was_conn = false;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        was_conn = true;

        uint8_t header[OTA_HEADER_LEN];
        esp_err_t err = read_exact(header, sizeof(header), pdMS_TO_TICKS(5000));
        if (err == ESP_ERR_TIMEOUT) {
            if (s_state == OTA_STATE_RECEIVING) {
                abort_session("timeout aguardando dados");
            }
            continue;
        }
        if (err != ESP_OK) {
            continue;
        }

        if (memcmp(header, OTA_MAGIC, sizeof(OTA_MAGIC)) != 0) {
            ESP_LOGW(TAG, "Frame sem magic");
            send_status(OTA_STATUS_BAD_FRAME, "magic invalido");
            abort_session("frame invalido");
            continue;
        }

        uint8_t type = header[4];
        uint16_t len = rd16(&header[5]);
        uint32_t crc = rd32(&header[7]);

        if (len > OTA_MAX_CHUNK) {
            ESP_LOGW(TAG, "Frame grande demais: %u", len);
            send_status(OTA_STATUS_BAD_FRAME, "frame grande");
            abort_session("frame grande");
            continue;
        }

        err = read_exact(s_payload, len, pdMS_TO_TICKS(2000));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Payload incompleto (%u bytes)", len);
            send_status(OTA_STATUS_ABORTED, "payload incompleto");
            abort_session("payload incompleto");
            continue;
        }

        if (esp_rom_crc32_le(0, s_payload, len) != crc) {
            ESP_LOGW(TAG, "CRC invalido");
            send_status(OTA_STATUS_BAD_FRAME, "crc invalido");
            continue;
        }

        handle_frame(type, s_payload, len);
    }
}

// ---------------------------------------------------------------------------
// Callback do SPP
// ---------------------------------------------------------------------------
static void spp_cb(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    switch (event) {
    case ESP_SPP_INIT_EVT:
        if (param->init.status == ESP_SPP_SUCCESS) {
            esp_err_t err = esp_spp_start_srv(ESP_SPP_SEC_AUTHENTICATE,
                                              ESP_SPP_ROLE_SLAVE,
                                              OTA_SPP_SCN, OTA_SERVER_NAME);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_spp_start_srv: %s", esp_err_to_name(err));
            }
        } else {
            ESP_LOGE(TAG, "SPP init status=%d", param->init.status);
        }
        break;

    case ESP_SPP_START_EVT:
        ESP_LOGI(TAG, "Servidor SPP ouvindo (canal RFCOMM %u)",
                 param->start.scn);
        break;

    case ESP_SPP_SRV_OPEN_EVT:
        if (param->srv_open.status == ESP_SPP_SUCCESS) {
            s_conn_handle = param->srv_open.handle;
            s_conn = true;
            ESP_LOGI(TAG, "Cliente OTA conectado");
        } else {
            ESP_LOGW(TAG, "SRV_OPEN status=%d", param->srv_open.status);
        }
        break;

    case ESP_SPP_CLOSE_EVT:
        s_conn = false;
        ESP_LOGW(TAG, "Cliente OTA desconectado");
        break;

    case ESP_SPP_DATA_IND_EVT:
        if (s_conn && param->data_ind.len > 0) {
            size_t written = xStreamBufferSend(s_rx, param->data_ind.data,
                                               param->data_ind.len,
                                               pdMS_TO_TICKS(1000));
            if (written != param->data_ind.len) {
                ESP_LOGE(TAG, "Buffer de recepcao cheio (%u/%u)",
                         (unsigned)written, param->data_ind.len);
            }
        }
        break;

    case ESP_SPP_WRITE_EVT:
        if (param->write.status != ESP_SPP_SUCCESS) {
            ESP_LOGW(TAG, "SPP write status=%d", param->write.status);
        }
        xSemaphoreGive(s_tx_done);
        break;

    case ESP_SPP_CONG_EVT:
        ESP_LOGD(TAG, "SPP congested=%d", param->cong.cong);
        break;

    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// API publica
// ---------------------------------------------------------------------------
void bt_ota_init(void)
{
    s_rx = xStreamBufferCreate(OTA_RX_BUFFER_SIZE, 1);
    configASSERT(s_rx != NULL);

    s_tx_done = xSemaphoreCreateBinary();
    configASSERT(s_tx_done != NULL);

    // Normalmente o PSA ja foi inicializado pelo esp_system; a chamada e
    // idempotente e garante o SHA-256 disponivel.
    psa_status_t psa_err = psa_crypto_init();
    if (psa_err != PSA_SUCCESS) {
        ESP_LOGE(TAG, "psa_crypto_init: %d", (int)psa_err);
    }

    ESP_ERROR_CHECK(esp_spp_register_callback(spp_cb));

    esp_spp_cfg_t cfg = {
        .mode = ESP_SPP_MODE_CB,
        .enable_l2cap_ertm = true,
        .tx_buffer_size = 0, // so usado no modo VFS
    };
    ESP_ERROR_CHECK(esp_spp_enhanced_init(&cfg));

    xTaskCreate(ota_task, "ota_task", 6144, NULL, 5, NULL);
    xTaskCreate(ota_led_task, "ota_led", 2048, NULL, 3, NULL);

    ESP_LOGI(TAG, "OTA via SPP pronta (canal RFCOMM %d)", OTA_SPP_SCN);
}

bool bt_ota_is_active(void)
{
    return s_active;
}
