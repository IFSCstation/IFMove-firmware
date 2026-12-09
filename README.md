# IFMove-firmware

Gamepad Bluetooth Classic (BR/EDR) HID para ESP32, com atualizacao de firmware
por Bluetooth (SPP).

## Compilar e gravar por USB

```bash
~/.platformio/penv/bin/pio run -e esp32dev -t upload
```

A primeira gravacao com a tabela de particoes nova (`partitions_ota.csv`) deve
ser feita por USB. Depois disso o firmware pode ser atualizado por Bluetooth.

## OTA por Bluetooth (SPP)

O firmware expoe o servico Serial Port Profile (SPP) **IFMove OTA** no canal
RFCOMM 3. O servidor aceita a imagem `.pio/build/esp32dev/firmware.bin` e grava
na particao OTA inativa (`ota_0`/`ota_1`, 960 KB cada).

O protocolo tem frames com CRC32 e a imagem inteira e conferida por SHA-256
antes do boot ser alterado. Se a nova imagem falhar antes de confirmar o boot,
o bootloader faz rollback para a anterior (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`).

### Preparar o PC (Linux)

O aparelho precisa estar pareado e confiavel no PC:

```bash
bluetoothctl pair AA:BB:CC:DD:EE:FF
bluetoothctl trust AA:BB:CC:DD:EE:FF
```

Se o gamepad estiver conectado como HID em outro host, desconecte-o de la
antes (o mesmo vinculo Bluetooth e usado para o SPP).

### Enviar o firmware

```bash
python3 tools/ota_spp.py                    # descobre o IFMove e o canal via SDP
python3 tools/ota_spp.py --mac AA:BB:CC:DD:EE:FF
python3 tools/ota_spp.py --image .pio/build/esp32dev/firmware.bin --channel 3
```

O script usa somente a biblioteca padrao do Python. Ele mostra o progresso,
confere as respostas do dispositivo e termina quando o IFMove reinicia na nova
imagem. Durante a atualizacao o LED faz uma animacao de arco-iris; ao concluir
ele fica verde (ou vermelho em caso de falha).

### Detalhes

- `src/bt_ota.h` documenta o protocolo de frames (`IFOA` + tipo + tamanho + CRC32).
- Cada frame de dados (ate 4096 bytes) recebe um ACK, o que da fluxo e deteccao
  de erro sem estourar o buffer do ESP32.
- A atualizacao roda em uma task propria; os relatorios HID sao pausados
  enquanto ela esta ativa.
- O log do servidor SPP aparece no monitor serial (`pio device monitor`).
