# Ath10kMac 0.0.95 — Xcode product fix

## Português

O projeto usava um target nativo do Xcode com uma etapa que executava `make kext`. O Makefile gerava o executável em `build/out/Ath10kMac.kext/Contents/MacOS/Ath10kMac`, mas a etapa não o copiava para o produto nativo. Assim, o Xcode podia apresentar outro bundle contendo apenas o Info.plist processado por ele.

A referência em Products também usava um caminho relativo ao código-fonte. Ela agora aponta para `BUILT_PRODUCTS_DIR`. A etapa declara o executável nativo como saída e chama `scripts/build-xcode.sh`, que executa o Makefile, exige um binário não vazio, verifica x86_64 e copia para `TARGET_BUILD_DIR/EXECUTABLE_PATH`. O script não sobrescreve o Info.plist processado pelo Xcode. As configurações Debug/Release explicitam x86_64 e permitem ao Makefile gerenciar suas dependências sem o sandbox de scripts do Xcode.

O GitHub Actions passa a compilar o target nativo e verificar que o produto contém o mesmo executável de `build/out`.

### Usar no Xcode

1. Extraia o pacote atualizado e abra `Ath10kMac.xcodeproj`.
2. Execute **Product → Clean Build Folder**, depois **Product → Build**.
3. No grupo **Products**, use **Show in Finder** em `Ath10kMac.kext`.
4. Confira `Contents/MacOS/Ath10kMac` dentro do produto.

A saída do Makefile continua em `build/out/Ath10kMac.kext`. A pasta `Ath10kMac.kext` na raiz do código-fonte é o modelo de empacotamento e contém apenas o Info.plist antes da compilação; use uma das saídas compiladas.

Esta é uma revisão de build da **0.0.95**. O código do driver, o protocolo de controle e a correção DMA permanecem com os mesmos bytes do pacote anterior. Se estiver substituindo apenas a integração local do Xcode, atualize `Ath10kMac.xcodeproj/project.pbxproj` e adicione `scripts/build-xcode.sh` juntos.

### Validação

Sete testes executam o script real extraído do projeto com make/xcrun simulados. Eles verificam a inclusão do executável, preservação do Info.plist, falha do Makefile com binário antigo presente, arquivo ausente/vazio, arquitetura recusada e destino igual à origem. Sintaxe shell e YAML também foram verificadas.

O ambiente de edição é Linux. Estes testes não constituem compilação nativa no Xcode; a execução nativa foi acrescentada ao workflow para validação no Mac/CI. A resolução do problema de repouso ainda depende do teste da kext no equipamento afetado.

## English

The Makefile built the executable in `build/out`, while the native Xcode target could produce a separate bundle containing only its processed Info.plist. The Products reference now uses `BUILT_PRODUCTS_DIR`, and the real build phase stages the verified x86_64 executable into `TARGET_BUILD_DIR/EXECUTABLE_PATH` without overwriting Xcode's plist. Missing/empty binaries and failed make/lipo checks fail the build.

Open the updated project, use Product → Clean Build Folder, then Build. Use Show in Finder on the product under Products. The Makefile's complete kext remains in `build/out/Ath10kMac.kext`; the top-level source bundle is only a template.

The driver remains **0.0.95**, with byte-identical runtime/DMA sources. The local integration requires both the updated project file and the new build script. Seven isolated staging/error-path tests, shell syntax and workflow YAML checks passed. Native Xcode execution is pending and is now checked by CI. Hardware sleep/wake validation remains pending.

## Correção da chamada lipo

A chamada usa `xcrun lipo "$built" -verify_arch x86_64`: o arquivo precede a opção, pois os argumentos seguintes a `-verify_arch` são nomes de arquiteturas. O teste de integração também passou a reproduzir essa interpretação e rejeitar a ordem anterior. A versão continua 0.0.95.
