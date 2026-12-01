# Ath10kMac 0.0.95 — DMA allocation after sleep

## Português

A 0.0.94 não resolveu a falha de repouso de forma consistente no equipamento reportado. O novo diagnóstico mostra `CE4RingSelectedEntries=0`, três repetições e `invalid-32bit-dma-segment`: os quatro tamanhos de CE4 foram tentados sem obter um segmento válido. O target probe não chegou a ser executado.

Esse código da 0.0.94 agrupava ponteiro CPU nulo, endereço DMA zero/acima de 32 bits, segmento curto e desalinhamento. Portanto, o relato identifica o estágio, mas ainda não prova qual condição ocorreu no hardware.

O XNU pode usar páginas auxiliares separadas quando precisa atender às restrições DMA sem um mapper. Uma área fisicamente contígua acima de 4 GiB não garante que o segmento DMA auxiliar também seja contíguo. Isso é compatível com a falha dos quatro tamanhos, cujo mínimo é 8 KiB.

### Alteração candidata

- Sem mapper associado ao dispositivo: solicita primeiro memória contígua com máscara de 32 bits. Se falhar, tenta uma vez a política irrestrita anterior.
- Com mapper associado ao dispositivo: mantém a política irrestrita primeiro e tenta a máscara de 32 bits se ela falhar.
- Todos os caminhos continuam usando o mesmo mapper e `IODMACommand::kMapped`, endereçamento de 32 bits e sincronização explícita. O driver não substitui endereços DMA por endereços físicos nem trunca endereços inválidos.
- Mantém o fallback CE4 de 8.192, 4.096, 2.048 e 1.024 entradas da 0.0.94.
- Rejeita também uma faixa que cruza 4 GiB e uma geração de mapeamento que não avança até o fim do buffer.
- Acrescenta os campos `Ath10kCE4RingDMA...` com detalhe da rejeição, máscara, endereço físico, endereço DMA, tamanho do segmento, tamanho solicitado, offset final, número de segmentos e IOReturn.

`DMABackingAttempts` conta as políticas tentadas para o último tamanho de CE4, não o total de tamanhos. `DMAFailure...` preserva a última tentativa que falhou; esses valores podem existir mesmo após uma segunda política ter conseguido alocar. Consulte `CERingAllocationSucceeded` para o resultado global.

### Teste no Mac

Compile a kext, substitua a cópia efetivamente carregada no boot e reinicie. Confirme `DriverVersion=0.0.95`. Capture antes do repouso e imediatamente após uma falha:

```sh
ioreg -r -l -c Ath10kPCIDevice | grep -E 'Ath10k(DriverVersion|CE4Ring|CERingAllocation|CERingsAllocated|TargetProbeAttempted|FirmwareProfileAvailable|WMIInitSucceeded|ConnectionState|DMADeviceMapper|DMAQuarantine|PowerStatus)'
```

Teste vários ciclos de repouso com conexão e tráfego após acordar. Esta versão é candidata de correção; build nativo e comportamento da alocação real do macOS não foram exercitados neste ambiente Linux. A validação com mocks não substitui o teste no notebook afetado.

## English

The 0.0.94 report confirms that all four CE4 sizes failed the DMA-segment validation before target probing. Its error string combined several conditions, so the actual hardware failure is not yet narrowed to a specific address/length/alignment condition.

Version 0.0.95 prefers a contiguous 32-bit-mask backing allocation when there is no device-bound mapper and retains unrestricted backing as a bounded fallback. With a device-bound mapper it preserves the original unrestricted-first policy and tries the 32-bit mask second. Both attempts use the same mapper, mapped IODMACommand and explicit synchronization. Invalid addresses are never truncated or used as CPU physical addresses. Existing CE4 size fallback is retained.

Additional guards reject a DMA span crossing 4 GiB and a partial mapping offset. New `Ath10kCE4RingDMA...` properties preserve rejection details and segment metrics. Failure evidence describes the latest failed backing attempt, which may be followed by a successful attempt; use `CERingAllocationSucceeded` for the overall result.

Install the compiled 0.0.95 kext in the actual boot location, reboot, confirm the loaded version and capture the command above before/after sleep. Repeat sleep/wake and traffic tests. Native Xcode compilation, real macOS DMA behavior and a lasting hardware fix remain unverified here. See `validation/dma-sleep-0.0.95.json` for host checks.

## References

- [Apple XNU IODMACommand: bounce-page allocation](https://github.com/apple-oss-distributions/xnu/blob/main/iokit/Kernel/IODMACommand.cpp)
- [Apple: physical mask allocation](https://developer.apple.com/documentation/kernel/iobuffermemorydescriptor/1574833-initwithphysicalmask)

## Revisão de integração com Xcode

O pacote foi atualizado para incluir o executável no produto nativo do Xcode e verificar a saída no CI. A versão do driver continua 0.0.95. Consulte [BUILD-FIX-0.0.95.md](BUILD-FIX-0.0.95.md).

A revisão de build também corrige a ordem dos argumentos de `lipo` no script Xcode e no CI. O teste negativo reproduz a rejeição do caminho do arquivo usado como arquitetura.
