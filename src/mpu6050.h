#pragma once

#include <stdbool.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// MPU6050 (acelerometro + giroscopio) via I2C.
//
// Barramento padrao do ESP32: SDA=GPIO21, SCL=GPIO22. Ajuste abaixo se a placa
// usar outros pinos. O sensor responde em 0x68 (AD0=GND) ou 0x69 (AD0=3V3);
// o driver testa os dois.
// ---------------------------------------------------------------------------
#define MPU6050_SDA_GPIO 21
#define MPU6050_SCL_GPIO 22
#define MPU6050_I2C_HZ   400000

// Endereco principal (com AD0 em GND). O driver ainda tenta 0x69.
#define MPU6050_ADDR 0x68

// Fundo de escala do giroscopio: +-500 graus/s.
//   0 = +-250 (131.0 LSB/(graus/s))
//   1 = +-500 (65.5)
//   2 = +-1000 (32.8)
//   3 = +-2000 (16.4)
#define MPU6050_GYRO_FS_DPS  500.0f
#define MPU6050_GYRO_SENS    65.5f
#define MPU6050_GYRO_FS_BITS 0x08 // FS_SEL = 1

// Fundo de escala do acelerometro: +-4g (8192 LSB/g).
#define MPU6050_ACCEL_SENS    8192.0f
#define MPU6050_ACCEL_FS_BITS 0x08 // AFS_SEL = 1

// Zona morta do giroscopio ja convertida para o eixo HID (-32767..32767).
// Evita tremor do relatorio quando o sensor esta parado.
#define MPU6050_GYRO_DEADZONE 150

// Inverte um eixo caso a orientacao da placa assim exija.
#define MPU6050_GYRO_SIGN_X 1
#define MPU6050_GYRO_SIGN_Y 1
#define MPU6050_GYRO_SIGN_Z 1

// Cria o barramento I2C, lista os dispositivos encontrados e configura o
// MPU6050. Retorna true se o sensor foi inicializado.
bool mpu6050_init(void);

// true se o sensor inicializou corretamente.
bool mpu6050_present(void);

// Le o giroscopio e devolve os eixos escalados para -32767..32767 (mesma faixa
// dos eixos de movimento do relatorio HID). Retorna false se a leitura falhar.
bool mpu6050_read_gyro(int16_t *gx, int16_t *gy, int16_t *gz);

// Le o acelerometro em unidades de g (1.0 = 1g). Retorna false se falhar.
bool mpu6050_read_accel(float *ax, float *ay, float *az);
