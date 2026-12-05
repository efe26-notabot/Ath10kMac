# Ath10kMac 0.0.98 — QCA9377 BMI diagnostic scope

## Português brasileiro

Candidata para corrigir trabalho diagnóstico excessivo na inicialização da QCA9377, identificada no relato da 0.0.97. O IORegistry do usuário confirma seleção exata de board Dell 1028:1810, WMI ativo, link Ethernet ativo e conexão WPA2; o boot continua lento.

A flag _bmiEvidenceCondition preservava o estado do primeiro GET_TARGET_INFO. Após a identidade ser validada, comandos READ_MEMORY continuavam acionando captureBMIROMEvidence(true), com quatro leituras DMA CE7 por chamada elegível. O transporte agora usa uma condição local ao comando atual e à primeira consulta de identidade. As evidências anteriores permanecem como histórico; não são usadas para decidir se outro comando deve executar DMA diagnóstico.

- Mantém as leituras normais e a verificação integral do firmware, as regras de board, PLL/OTP e a validação da identidade da ROM.
- Mantém evidência de falha no GET_TARGET_INFO inicial, limites de endereço, ordem RX antes de TX e bloqueio após DMA incerto.
- Evita que consultas pós-download ou timeouts de READ_MEMORY sobrescrevam as evidências do primeiro GET_TARGET_INFO.
- Não altera os serviços de localização, a configuração do fuso, a autenticação do app nem o comportamento normal de CPU do agente.

O teste novo executa os métodos reais de identidade e transporte. Ele falhou na 0.0.97 ao detectar DMA diagnóstico extra no primeiro READ_MEMORY e passou após a correção. Verifica 2.899 leituras normais para cada chip, consulta pós-download, timeout, retenção de evidência e falha do próprio CE7 antes de qualquer BMI enviado. O mesmo teste foi incluído na rotina de board/BMI usada pelo GitHub Actions.

Passaram 14 testes Python de payload, 12 executáveis C++ de board/BMI/PLL/perfis com ASan/UBSan, o teste de recuperação/Info e a consistência de versões/sintaxe shell. Consulte validation/bmi-boot-0.0.98.json e os logs. Não foi feita compilação Xcode, medição de boot nem teste em placa física neste host Linux.

### Teste no Mac

Compile pelo Xcode com Clean Build Folder e use o produto construído, conforme README.md. A pasta Ath10kMac.kext na raiz é somente um modelo de fontes. Use a 0.0.98 como candidata de teste antes de publicar como correção confirmada.

1. Compare o tempo real até a tela de login, nas mesmas condições da 0.0.97.
2. Confirme Ath10kDriverVersion=0.0.98, WMI ativo, conexão e tráfego.
3. O contador CE7 deve cair bastante; ele não precisa zerar. A contagem de READ_MEMORY e a verificação do firmware continuam existindo.
4. Preserve uma cópia da 0.0.97 para comparação e teste também uma QCA6174, incluindo repouso.

```sh
ioreg -r -l -w 0 -c Ath10kPCIDevice | grep -E '"Ath10k(DriverVersion|CE7DiagTransactionCount|BMIReadMemoryTransactionCount|FirmwareReadbackSucceeded|WMIInitSucceeded|WMIRuntimeActive|ConnectionState|DMAQuarantine)"'
```

Os prints também mostram busy timeouts de PXSX e falhas de dependência IOVersatile. A correção remove uma falha concreta da kext, mas o tempo total de boot precisa ser medido para saber se há outros atrasos.

## English

This is a source-only test candidate for excessive QCA9377 boot diagnostics. A retained flag from the first BMI_GET_TARGET_INFO query was enabling four CE7 diagnostic reads during later eligible BMI transactions, including firmware READ_MEMORY verification. Evidence collection is now scoped to the current initial identity command. Normal firmware readback, board matching, ROM validation, DMA completion checks and the no-retry policy remain intact.

The regression reproduced the problem on the original 0.0.97 transport. It passes after the fix, with 2,899 normal readback replies for each chip and no repeated diagnostic DMA. Existing board, PLL, firmware, BMI timeout and ROM evidence tests also pass under host ASan/UBSan mocks. Native Xcode compilation, real boot-time improvement, networking and sleep need Mac verification.

This release does not claim to repair Location Services or high steady-state CPU usage. The screenshots show US/Pacific rather than the user's Vietnam time zone. Keep automatic network time enabled and select Hanoi manually if automatic time-zone detection is unavailable. Native location permission checks and the current Ethernet-style driver architecture are discussed in QCA9377-0.0.98-analysis.md.

Suggested commit:

    Fix retained BMI evidence flag causing repeated QCA9377 boot diagnostics
