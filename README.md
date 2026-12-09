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

## Mapear botoes pela GUI (HID)

O LED RGB esta desligado, entao o output report 2 do HID (antes R/G/B) e
reutilizado como canal de configuracao. O PC envia:

```text
[report_id=2, comando, arg1, arg2]
```

e o dispositivo ajusta o mapa GPIO -> botao em tempo de execucao. Os comandos
estao em `src/config.h` (`BTN_CFG_CMD_*`).

### Permissao no hidraw (uma vez)

O IFMove precisa estar conectado como HID. Instale a regra udev:

```bash
sudo cp tools/99-ifmove-hidraw.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
# reconecte o IFMove
```

Sem a regra, a GUI pede para rodar com `sudo` ou instalar a regra.

### Abrir a GUI

```bash
python3 tools/ifmove_map_gui.py
# escolhendo o no e a ordem dos pinos
python3 tools/ifmove_map_gui.py --path /dev/hidraw1 --pins 14,25,27,26
```

A GUI lista os pinos, o botao de saida e o pull de cada um. Pressione um botao
fisico para ver qual pino acende; mude a saida e observe o controle no host.

O pull interno pode ser trocado em tempo de execucao (`gpio_set_pull_mode`):

- **Pull-up (ativo baixo)**: botao liga o pino ao GND.
- **Pull-down (ativo alto)**: botao liga o pino ao 3V3.
- **Flutuante**: usa resistor externo.

O pull e a polaridade sao ajustados juntos (pull-up => `active_low`, pull-down =>
`active_high`). Pinos 34-39 nao tem pull interno.

- **Aplicar todos**: envia o mapa e os pulls atuais.
- **Salvar no dispositivo**: grava o mapa no NVS (vale apos reboot).
- **Restaurar padrao**: volta ao mapa padrao e grava.
- **Exportar C**: gera o trecho `s_buttons[]` para colar em `src/inputs.c`.

### Sem GUI (scripts/CI)

```bash
python3 tools/ifmove_map_gui.py --list
python3 tools/ifmove_map_gui.py --set 14=1,25=2,27=3,26=4 --save
python3 tools/ifmove_map_gui.py --set 14=1,25=2,27=3,26=4 --pull 14=0,25=0,27=0,26=0 --save
python3 tools/ifmove_map_gui.py --reset --save

## Calibracao analogica (joystick)

Se os eixos nao ficarem centrais em repouso ou tiverem faixa desigual, use o
modo de calibracao da GUI:

1. Abra `python3 tools/ifmove_map_gui.py`.
2. Na secao "Calibracao analogica", clique **Iniciar** no eixo X.
3. Mexa o joystick em todas as direcoes (cima, baixo, esquerda, direita) para
   capturar o min e o max brutos do ADC.
4. Clique **Parar**. Repita para o eixo Y.
5. Clique **Salvar calibracao (NVS)** para gravar centro e zona morta no
   dispositivo (valem apos reboot).

Durante a calibracao, a GUI mostra o valor bruto do ADC (0..4095) e o min/max
capturado em tempo real.

Por baixo dos panos, o firmware calcula `centro = (min + max) / 2` e uma zona
morta de ~5% do range capturado, armazenando no NVS junto com o mapa de botoes.
```
