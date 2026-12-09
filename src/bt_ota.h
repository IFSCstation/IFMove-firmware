#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// OTA via Bluetooth Classic (SPP / RFCOMM)
//
// O servidor SPP "IFMove OTA" escuta no canal RFCOMM OTA_SPP_SCN. O envio e
// feito por um protocolo de frames binarios simples (ver src/bt_ota.c):
//
//   Frame: "IFOA" | tipo (u8) | tamanho (u16 LE) | crc32 (u32 LE) | payload
//
//   BEGIN (1): payload = tamanho da imagem (u32 LE) + sha256 da imagem (32 B)
//   DATA  (2): payload = bytes da imagem (ate 4096)
//   END   (3): payload vazio; grava a imagem e reinicia
//   ABORT (4): payload vazio
//   STATUS (0x81, resposta): payload = codigo (u8) + mensagem ASCII opcional
//
// O utilitario tools/ota_spp.py implementa esse protocolo no PC.
// ---------------------------------------------------------------------------

// Canal RFCOMM fixo do servidor de OTA (o SDP tambem anuncia o servico).
#define OTA_SPP_SCN 3

// Inicializa o servidor SPP. Deve ser chamado DEPOIS de bt_hid_init(),
// pois o Bluedroid ja precisa estar habilitado.
void bt_ota_init(void);

// true enquanto uma imagem esta sendo recebida/gravada.
bool bt_ota_is_active(void);

#ifdef __cplusplus
}
#endif
