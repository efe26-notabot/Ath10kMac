# Ath10kMac 0.0.97 — DS Parameter decoding in 5 GHz scans

## Português

Candidata baseada na 0.0.96. Este pacote contém o projeto-fonte completo, não uma kext pré-compilada. A descoberta em 5 GHz precisa ser validada no notebook afetado.

### Evidências recebidas

Relato de uma QCA6174 no Vietnã, Ath10kMac 0.0.96, app 1.0.1 e macOS 15.8.3 (24H241):

- Scan inicial (`generation=0`) concluído em 19.092 ms, com 38 canais informados e visitados. As máscaras de visita e de informações de canal são `274877906943`, equivalentes aos 38 bits habilitados.
- País configurado `00`, EEPROM/domínio 108 (`0x6c`) e limites do firmware de 4.920 a 6.100 MHz para a faixa de 5 GHz. Não há exclusão dos canais baixos de 5 GHz pelo filtro de frequências do host nessa captura.
- Cache com 24 entradas de capacidade 64 e overflow zero. Todas as entradas listadas têm canais de 2,4 GHz. A ausência já existe antes da exibição pelo app; o cache não saturou nesse scan.
- 3.152 mensagens de management: 3.123 aceitas, 27 rejeitadas como `ds-parameter` e duas ignoradas. Os valores de mensagens aceitas contam atualizações, não redes distintas.
- Runtime ativo, RX pronto e conexão WPA2 no canal 9.

A 0.0.96 não registra o canal nem o conteúdo do DS que causou cada rejeição. Portanto, os 27 descartes **não provam** que os frames rejeitados são da rede de 5 GHz do usuário. Os contadores `rx-frames=0` também aparecem nos canais de 2,4 GHz onde há recepção confirmada; isoladamente, não demonstram ausência de RF em 5 GHz.

### Defeito reproduzido e correção

Em `recordWMIBSS`, a condição `f[p] > 14` rejeitava todo DS Parameter que carregasse um canal de 5 GHz. Um teste com o código inalterado da 0.0.96 reproduziu `channel=36 ds=1 ht=0 reason=ds-parameter`.

A 0.0.97 aceita um DS de um byte quando o canal está no plano suportado e na mesma faixa do canal informado pelo RX. Recepção em canal adjacente dentro da mesma faixa continua aceita. Permanecem as verificações de limites dos elementos, duplicação, canal não suportado e conflito entre DS e HT Operation. Não foram alterados os parâmetros de país, limites do firmware, lista de canais, segurança ou cache de 64 BSSIDs. A versão 1.0.1 do app pode ser mantida.

O caminho de referência do Linux usa o DS Parameter de um byte também no ramo que inclui 5 GHz e consulta HT Operation quando não encontra um DS adequado. Fonte consultada: [Linux net/wireless/scan.c](https://code.googlesource.com/linux/torvalds/linux/+/de03b17ec046d81c4713bc54306579b9024fc513/net/wireless/scan.c), `cfg80211_get_ies_channel_number`.

### Diagnósticos novos

- `Ath10kBSSReceived2G/5G`: mensagens entregues pelo firmware ao decodificador com canal suportado, antes da validação do frame.
- `Ath10kBSSAccepted2G/5G`: atualizações aceitas no cache por faixa, incluindo repetições do mesmo AP.
- `Ath10kBSSRejected2G/5G`: rejeições do parser por faixa. Erros RX e frames ignorados continuam com contadores próprios.
- `Ath10kBSSLastRejectChannel`: canal da última rejeição do parser, preservado mesmo após frames válidos.
- `Ath10kBSSDSRejectChannel/Length/Value/Reason`: canal RX, tamanho, valor e motivo do último DS rejeitado. O valor `4294967295` indica que não havia um valor de DS de um byte para registrar.

Motivos de DS: `duplicate`, `length`, `channel-unsupported` e `channel-band-mismatch`. As informações não contêm SSID, BSSID ou senha.

### Teste no notebook

1. Compile no Xcode com **Product → Clean Build Folder**, instale o produto completo e reinicie. Confirme `Ath10kDriverVersion=0.0.97`.
2. Com as duas faixas do roteador habilitadas, desconecte no app e solicite uma nova pesquisa. Aguarde terminar; o contador `Ath10kWMIScanGeneration` deve aumentar em relação à coleta anterior.
3. Confira se as redes de 5 GHz aparecem, com mesmo nome e com nomes separados. Registre o canal primário e mantenha canal, largura e segurança iguais entre os testes.
4. Colete, antes de iniciar outra pesquisa:

```sh
ioreg -r -l -w 0 -c Ath10kPCIDevice | grep -E '"Ath10k(DriverVersion|WMIScan(Status|Generation|VisitedMask)|BSS(Count|Capacity|Overflow|Malformed|Received[25]G|Accepted[25]G|Rejected[25]G|LastRejectChannel|DSReject[^"]*|Reject[0-9]+))"'
```

Se `Received5G=0`, o host não observou management de 5 GHz no caminho monitorado nessa coleta, e a investigação deve continuar no firmware/scan/RF. Se `Received5G` cresce mas `Accepted5G` continua zero, os novos motivos e canais de rejeição ajudam a localizar o descarte no parser. Se `Accepted5G` cresce e o app não mostra as entradas, compare a exportação do cache com a atualização da lista do app.

### Validação

- Regressão do DS presente em 5 GHz reproduzida na 0.0.96 original.
- Testes do parser real nos 38 canais: DS-only, HT-only e DS+HT; SSIDs iguais e diferentes em ambas as ordens; recepção adjacente; elementos inválidos, truncados, duplicados, conflitantes e entre faixas.
- Testes da entrega WMI/HTC ao cache, scan, regras regulatórias, parser das capacidades do firmware, conexão e APIs de controle/recuperação, com ASan/UBSan em mocks de IOKit.
- Testes de board/CE4/BMI/PLL e 28 testes Python, incluindo staging do produto Xcode com ferramentas simuladas.

Os logs e metadados estão em `validation/`. Não houve compilação nativa Apple Clang nem teste de RF neste ambiente. Não se afirma que o problema do notebook foi resolvido antes do reteste.

Arquivos alterados em relação à 0.0.96: `CHANGED-FILES-0.0.97.txt`. Commit sugerido: `Fix 5 GHz DS Parameter parsing and add per-band scan diagnostics`.

## English

This **source-only fix candidate** preserves the 0.0.96 DMA/sleep fixes and works with app 1.0.1. Hardware validation is pending.

The supplied capture reports all 38 scan channels visited, an unconstrained host 5 GHz frequency range for the planned channels, and only 24/64 cached networks with no overflow. All cached entries are 2.4 GHz. There are 27 DS Parameter rejects, but the old diagnostics do not identify their RX channels or DS values.

The old decoder rejects a DS channel greater than 14. This was reproduced with the actual 0.0.96 parser and a synthetic channel-36 beacon. Version 0.0.97 accepts supported DS channels from the same band as RX, preserving bounded parsing, duplicate/conflict checks, regulatory rules and connection checks. Neither country selection nor the app was changed.

Per-band receive/accept/reject counters and persistent DS rejection context allow the next capture to distinguish firmware delivery from host parser rejection. A new explicit scan, then hardware discovery and connection tests, are required to establish whether this defect caused the reported failure. Host regression logs are included; native Apple Clang and radio tests were not performed here.
