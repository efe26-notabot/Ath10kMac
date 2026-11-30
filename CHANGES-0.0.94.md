# Ath10kMac 0.0.94 — recuperação de alocação CE4 pós-repouso (experimental)

## Motivo

Na 0.0.93, o snapshot anterior ao repouso tinha `Ath10kCERingsAllocated=7`, `Ath10kCE4SourceRingBytes=65536`, BMI/firmware/WMI ativos e `connected-wpa2`. Depois do repouso, surgiu uma nova instância de `Ath10kPCIDevice`, com `Ath10kCERingsAllocated=4` e `Ath10kCERingAllocatedBytes=5504`, sem chegar ao probe do chip. A sequência de alocação do driver indica falha na criação do CE4 (8.192 descritores, 64 KiB). O perfil de firmware indisponível é um efeito secundário desse bloqueio.

Os snapshots não registram o retorno exato da API que falhou, nem provam se a origem é fragmentação física, falha de preparação, IODMACommand ou mapeamento 32-bit.

## Alterações

- Preserva CE4 de 8.192 entradas sempre que possível (64 KiB).
- Apenas quando CE4 falhar, tenta 4.096 (32 KiB), 2.048 (16 KiB) e 1.024 entradas (8 KiB); não reduz outros CEs.
- `ceHostConfig()` por instância retorna a dimensão efetivamente alocada para CE4. Caminhos de inicialização, reset/verificação, TX, índice circular e watchdog usam a mesma dimensão, sem modificar o perfil global.
- Falha total mantém o comportamento seguro de liberar todos os anéis e abortar o probe.
- Adiciona estágios de falha de alocação do buffer DMA e os campos do IORegistry: `Ath10kCE4RingSelectedEntries`, `Ath10kCE4RingRetryCount`, `Ath10kCE4RingFallbackUsed`, `Ath10kCE4RingLastAllocationFailure`, `Ath10kCE4RingFirstAllocationFailure`.
- Atualiza a versão da kext e do UserClient para 0.0.94.
- Adiciona teste ASan/UBSan que extrai o `allocateCERings()` e o `ceHostConfig()` de produção e valida os tamanhos padrão, fallback e falha total.

## Limitações

- Esta versão é um candidato a teste, não uma correção confirmada em hardware. Não foi compilada nem executada no macOS neste ambiente Linux.
- Se CE4 continuar falhando mesmo com 8 KiB, o IORegistry aponta o estágio exato para investigação.
- O teste confirma coerência de índices e programação pelo código-fonte, mas não substitui o teste real de tráfego em 2,4/5 GHz e suspend/resume.

## Diagnóstico pós-repouso

```sh
ioreg -r -l -c Ath10kPCIDevice | grep -E 'Ath10k(DriverVersion|CERingsAllocated|CERingAllocationSucceeded|CE4Ring|CE4SourceRingBytes|TargetProbeAttempted|FirmwareProfileAvailable|WMIInitSucceeded|ConnectionState|PowerSleepCount|PowerWakeCount)'
```

A retomada esperada deve ter `Ath10kCERingAllocationSucceeded=Yes`, `Ath10kTargetProbeAttempted=Yes`, `Ath10kFirmwareProfileAvailable=Yes` e, após reconexão, `Ath10kConnectionState=connected-wpa2` (ou o modo de segurança configurado).

## Revisão 2 — correção de compilação

- Adiciona `Ath10kCERing::lastAllocationFailure()` como delegação ao diagnóstico já disponível em `Ath10kDMABuffer`. Sem isso, a compilação falha nas chamadas de `Ath10kPCIDevice::allocateCERings()` (linhas 6718 e 6733 no projeto original 0.0.94).
- Nenhuma alteração no algoritmo de fallback CE4 ou na sequência de recuperação de energia nesta revisão.
- Testes locais com mocks: compilação da interface de `Ath10kCERing`, fallback CE4, notificações de energia e conexão. Compilação nativa com Xcode e teste em hardware ainda pendentes.
