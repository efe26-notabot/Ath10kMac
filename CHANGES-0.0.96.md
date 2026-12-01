# Ath10kMac 0.0.96 — HTT RX initialization after sleep

## Português

Esta é uma **candidata de correção**, baseada no projeto 0.0.95 que inclui os ajustes de DMA, CE4 e compilação pelo Xcode. O retorno do repouso ainda precisa ser confirmado no notebook afetado.

### O que os novos registros mostram

Antes do repouso, `Ath10kRxSetupStage=6`, runtime ativo, scan concluído e 20 redes. Depois, `Ath10kRxSetupStage=4`, status `htt-rx-allocation`, runtime parado e scan `not-run`. Isso localiza a falha na preparação da memória de recepção HTT, antes da busca de redes. O sucesso do WMI INIT não garante que a preparação do RX também tenha terminado.

Na 0.0.95, a mesma mensagem `htt-rx-allocation` identifica três operações: índice de produção de 8 bytes, anel de endereços de 8 KiB ou pool de dados de 2.095.104 bytes (1.023 × 2.048). O registro antigo não distingue qual falhou. A exigência de um pool grande contíguo é uma fragilidade real do código; fragmentação após o repouso é uma hipótese plausível, não uma causa física comprovada pelos registros.

Contadores de sleep/wake zerados são compatíveis com uma nova instância após rematching. Não provam, isoladamente, que o sistema deixou de suspender a placa.

### Implementação

- Os 1.023 buffers de dados são mapeados individualmente desde a preparação inicial, com 2.048 bytes e alinhamento de 128 bytes por buffer. Não há mais alocação inicial de aproximadamente 2 MiB contíguos.
- O anel continua com 2.048 entradas e 1.023 buffers publicados, preservando o limite abaixo da metade do anel. O anel e seu índice continuam separados dos dados.
- Cada endereço publicado vem de `IODMACommand`, validado para DMA de 32 bits. São mantidos o mapper, a política de backing da 0.0.95 e os modos de cache.
- O primeiro recebimento já sincroniza o buffer individual. A reciclagem reutiliza esse mapeamento, sem alocar outro buffer no caminho de recepção e sem reescrever buffers vizinhos pertencentes ao dispositivo.
- Permanecem as verificações de indicação, `MSDU_DONE`, ownership, timeout, reset e quarentena. Falha parcial de preparação não publica o anel; seus mapeamentos permanecem sob o ciclo de encerramento seguro do driver.
- O IORegistry passa a distinguir índice, anel e buffer de dados, incluindo o número do buffer, quantidade alocada e evidências da falha DMA.
- Quando o runtime está inativo, a resposta `Status` entrega seu motivo de parada ao app. Isso corrige o diagnóstico enganoso `kext interrupted: none` sem mudar o protocolo do app.
- Versão atualizada para 0.0.96 no bundle, módulo, mensagens e API. O Makefile conhece o novo cabeçalho e o GitHub Actions executa também a regressão de RX/recuperação.

O firmware recebe uma lista de endereços de payload, sem exigir que todos os payloads sejam adjacentes. A referência Linux aloca e mapeia cada buffer de RX separadamente em `__ath10k_htt_rx_ring_fill_n`; mantém o anel e o índice em alocações próprias. Referência consultada: [Linux ath10k/htt_rx.c](https://code.googlesource.com/linux/torvalds/linux/+/dab01c597f6bd40e0efe7da967b8374ca1971b79/drivers/net/wireless/ath/ath10k/htt_rx.c), funções `__ath10k_htt_rx_ring_fill_n` e `ath10k_htt_rx_free`.

### Compilar e validar

Este ZIP contém o **projeto-fonte**, incluindo MacKernelSDK. Não contém uma kext já compilada. Abra `Ath10kMac.xcodeproj`, use **Product → Clean Build Folder** e compile. Use o produto em **Products → Show in Finder**, ou a saída completa `build/out/Ath10kMac.kext`. A pasta `Ath10kMac.kext` na raiz é o modelo de entrada.

As correções de staging do binário e da ordem dos argumentos de `lipo` da 0.0.95 foram preservadas. O comando de verificação correto é:

```sh
xcrun lipo build/out/Ath10kMac.kext/Contents/MacOS/Ath10kMac -verify_arch x86_64
```

Depois de instalar a kext compilada e reiniciar, confirme `Ath10kDriverVersion=0.0.96`. Repita vários ciclos de conectar, trafegar, repousar e despertar, coletando antes e depois:

```sh
ioreg -r -l -w 0 -c Ath10kPCIDevice | grep -E 'Ath10k(DriverVersion|HTTRxAlloc|RxSetup(Stage|Status)|WMIRuntime(Active|Status)|WMIScan(Status|Succeeded|Failed)|BSSCount|ConnectionState|PowerStatus|DMAQuarantine)'
```

Na inicialização concluída, espere `Ath10kHTTRxAllocationStatus=ready`, `Ath10kHTTRxAllocatedBuffers=1023`, `Ath10kRxSetupStage=6` e runtime ativo. Confirme que o app encontra redes e reconecta, com tráfego real após o despertar. Em caso de falha, os campos `Ath10kHTTRxAllocationComponent`, `...Failure`, `...FailureDetail` e `...FailureBuffer` identificam o ponto da parada. O identificador `4294967295` significa que a falha não corresponde a um buffer de dados individual.

### Validação disponível

Os testes usam GCC e mocks de IOKit no Linux; não substituem uma compilação Apple Clang ou um teste físico de repouso.

- `sh tests/run-rx-tests.sh`: helper DMA real e helper de preparação RX, modelo de memória fragmentada, buffers não adjacentes, backing alternativo com mapper, falhas iniciais/parciais, proteção de ownership e cache habilitado/desabilitado.
- Métodos reais de setup/refill/conexão: 2.200 ciclos de RX ordenado e de RX por endereço, wrap do anel, indicações parciais, buffers encadeados, primeiro recebimento com bounce e proteção de buffer vizinho ainda pertencente ao dispositivo.
- Testes de controle, recuperação, energia, IRQ, reserva de RX e encerramento DMA, incluindo retenção de mapeamentos quando não há parada segura.
- `sh tests/run-board-tests.sh`: seleção automática, CE4, BMI/PLL, board e fluxos QCA6174/QCA9377.
- `python3 -m unittest discover -s tests -p 'test_*.py' -v`: 28 testes, incluindo 7 de staging do produto Xcode com ferramentas simuladas e medição de pilha do controle/reset.

Os logs e o registro de validação estão em `validation/`. **Compilação nativa, velocidade e retorno do repouso com 0.0.96 permanecem pendentes de hardware.** A QCA9377 continua experimental; esta correção não comprova sua inicialização completa.

Arquivos alterados: `CHANGED-FILES-0.0.96.txt`. Patch relativo à última 0.0.95 entregue: `FIX-0.0.96.patch`.

Commit sugerido: `Fix HTT RX allocation after sleep and report runtime failures`.

## English

This is a **fix candidate**, based on 0.0.95 with its DMA, CE4 and Xcode build fixes preserved. Hardware sleep/wake validation is still required.

The new report localizes the stop to stage 4 (`htt-rx-allocation`), before scanning. That old status covers the producer index, address ring and initial payload pool; it does not prove which allocation failed or establish physical fragmentation as the root cause.

Version 0.0.96 removes the unnecessary 2,095,104-byte contiguous initial payload allocation. All 1,023 payload buffers now have independent 2,048-byte DMA mappings from startup, retained through refill. The 2,048-entry address ring, 32-bit DMA checks, mapper/backing policies, synchronization and ownership/reset/quarantine safeguards remain in place. RX no longer allocates a replacement mapping on the first completion.

IORegistry reports the failing RX component, buffer ID, allocated count and DMA failure evidence. An inactive runtime returns its actual stop reason to the app instead of a connection error that may still be `none`. No app protocol change is required.

This is a **source project**, not a prebuilt kext. Clean and build with Xcode, then install its complete product or `build/out/Ath10kMac.kext`. The top-level bundle is the source template. Verify loaded version 0.0.96 and repeat several real sleep/wake, scan, connection and traffic cycles. Use the diagnostic command above; a completed initialization reports `ready`, 1,023 allocated buffers, RX stage 6 and an active runtime.

Host ASan/UBSan tests cover production DMA/RX helpers, a fragmented-memory model, partial failures, first-post bounce synchronization, completion/refill, connection, power and safe release. Board regressions and the 28 Python tests also pass. Native Xcode staging tests use stub tools. **Native Apple Clang compilation, performance and hardware sleep/wake with this version are not verified here.** QCA9377 remains experimental.
