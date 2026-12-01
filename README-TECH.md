# DeepStore Native

Protótipo em C e SDL2 da DeepStore para ecrã de TV. Inclui uma entrada animada com logótipo e barra de carregamento, uma grelha de catálogo e barras de progresso nas transferências ativas. Cada ficha mostra descrição, versão, ficheiro, firmware testado quando indicado e fonte do autor.

## Executar no Windows

Se recebeste a prévia compilada, extrai o ZIP completo e abre `DeepStore.exe`. Mantém `SDL2.dll`, os ficheiros BMP e `startup.wav` na pasta do executável.

O som de abertura começa com a animação do logótipo e toca uma vez. Carrega numa tecla ou num botão do comando para saltar a introdução e parar o som. Se o áudio estiver indisponível, a app abre com a animação curta.

A intro revela o símbolo D e depois o logótipo completo com um efeito de relâmpago violeta sobre fundo preto. Define `DEEPSTORE_REDUCED_MOTION` para abrir diretamente no catálogo.

Para compilar a partir do código-fonte, instala CMake, um compilador C e o pacote de desenvolvimento SDL2 2.0.18 ou posterior que disponibilize o alvo `SDL2::SDL2`.

```sh
cmake -S . -B build
cmake --build build --config Release
```

Se o CMake não detetar o SDL2, passa `-DCMAKE_PREFIX_PATH=<pasta do SDK SDL2>` ao primeiro comando. O ficheiro `font.bmp` é copiado durante a compilação. O executável aceita `--smoke-test` para abrir uma janela oculta e testar a navegação até uma ficha.

## Controlos

O emparelhamento abre com **Create** no comando ou **F4** no teclado. Usa **Cruz** para gerar o código e autoriza-o em `/conta?emparelhar=1` com sessão iniciada. Enquanto o painel estiver aberto, a app verifica a autorização automaticamente. O código expira após dez minutos. A sessão fica em memória por até 24 horas. No painel de emparelhamento, **Cruz** termina uma sessão ativa. O transporte HTTPS na PS5 ainda precisa de ser validado na consola.

Na compilação com transferências diretas, prime Cruz ou Enter em **Descarregar** na ficha de SuperTuxKart, Celeste Classic ou ScreenTester5. A app apresenta a percentagem e guarda o ZIP depois de verificar o tamanho. No Windows, a pasta predefinida é `%APPDATA%\DeepStore\Downloads`. A variável `DEEPSTORE_DOWNLOAD_DIR` permite escolher uma pasta existente. A mudança do estado para concluído indica que o ficheiro foi guardado. A ação **Fonte oficial**, nas restantes fichas, abre a publicação do autor.

No Windows, a opção CMake `-DDEEPSTORE_DIRECT_DOWNLOAD=ON` ativa esta funcionalidade. Requer libcurl 7.85 ou posterior, a biblioteca dinâmica correspondente ao lado do executável se aplicável, e `ca-bundle.pem` na pasta da app. Os ficheiros temporários são removidos quando uma transferência falha ou é cancelada ao fechar a app. Esta funcionalidade transfere pacotes por HTTPS.

Abre **Entrar** com F2 ou Options e usa a conta do site DeepStore. No teclado, Tab muda de campo e Enter envia. Com o comando, navega nas teclas com o D-pad, seleciona com Cruz, muda de campo com Triângulo, apaga com Quadrado, alterna maiúsculas com R1 e envia com Options. Usa um teclado físico para caracteres que não estejam na grelha. Email e palavra-passe são enviados por HTTPS ao mesmo Supabase do site. A app não grava a palavra-passe nem mantém a sessão após fechar. A confirmação de email e a recuperação de palavra-passe continuam no site.

A interface usa um formato 16:9 e texto com suavização. No Windows prima F11 para alternar o ecrã inteiro. Podes iniciá-la com `DeepStore.exe --4k` para pedir uma janela de 3840 × 2160. A resolução física depende do ecrã e do ambiente de execução. As imagens dos autores variam em resolução.

- D-pad ou setas para percorrer a grelha.
- Quadrado ou F3 para pesquisar o catálogo. Usa o direcional e Cruz para escrever, Quadrado para apagar, Options para aplicar e Círculo para cancelar. No teclado, Enter aplica a pesquisa.
- O separador **Torrents** abre vazio e mostra as transferências pedidas nesta sessão. Em **Jogos PS5**, abre uma ficha e escolhe **Descarregar**. Quando o motor aceita o pedido, a app abre automaticamente o painel com capa, progresso e seeds. Há um limite de cinco transferências simultâneas.
- L1/R1 ou Page Up/Page Down para avançar por páginas.
- Triângulo ou Tab para mudar de categoria.
- Cruz ou Enter para abrir uma ficha.
- Círculo ou Esc para voltar. Na lista, este botão fecha a app.

O rodapé mostra os símbolos do comando. Na grelha, cada cartão mostra a capa inteira, a categoria, o título e a versão.

## Compilação para PS5

### Fontes para pesquisa

O catálogo nativo inclui XashPS5, Playden e PC5 em `catalog-extra.inc`, com ligações às publicações dos próprios autores. Estas fichas ficam disponíveis ao regenerar `catalog.inc` e apresentam uma capa de substituição enquanto o atlas não incluir a sua arte.

- [GitHub Releases](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases) é a fonte consultada pelo motor de descoberta. Procura anexos `.torrent` nas publicações dos autores e exige revisão antes de os incluir na app.
- [Brewology PS5](https://store.brewology.com/ps5/) e [RecompStore](https://recompstore.com/) ajudam a identificar projetos e os respetivos autores. A disponibilidade de um ZIP ou de uma ficha nestes catálogos não confirma a existência de um torrent.

A ficha distingue a estimativa de seeds obtida do tracker durante a revisão do número de seeds ligados que o motor mostra durante a transferência.

Para descobrir candidatos na Internet para a categoria Torrents, executa `node discover-publisher-torrents.mjs catalogo.json`. Podes acrescentar identificadores `autor/projeto` para limitar a pesquisa. O script consulta até cinco releases recentes por repositório, procura anexos .torrent e produz um relatório JSON. Um candidato precisa de revisão e de validação do info hash antes de entrar em `torrent-catalog.inc`. Se a API limitar a consulta, o relatório marca-a como incompleta.

No Ubuntu 24.04, acrescenta `llvm-18` aos pré-requisitos da toolchain. O SDK usa `llvm-config-18` para localizar `ld.lld`. Confirma a associação com `llvm-config-18 --bindir` antes do build.

O pacote de teste para PS5 valida primeiro o arranque, os gráficos e os controlos. O login e as transferências diretas ficam desativados nesse pacote até substituir ou adaptar a biblioteca de rede para a toolchain da consola.

O script aceita dois modos experimentais com uma biblioteca HTTPS fornecida à parte. Usa `bash build-ps5.sh PPSAxxxxx pairing /caminho/sdk-https` para compilar a conta e o emparelhamento. Usa `https` em vez de `pairing` para acrescentar downloads internos. O SDK deve fornecer `include/curl/curl.h` e `lib/libcurl.a` para PS5, incluindo as dependências TLS necessárias num arquivo estático compatível. Estes modos ainda aguardam uma biblioteca validada e teste em consola.

O motor BitTorrent em `native-torrent.cpp` é chamado pelo botão da ficha na categoria **Torrents** quando a compilação o inclui. Em desktop, CMake aceita `-DDEEPSTORE_BITTORRENT=ON` com libtorrent-rasterbar 2.0.11 ou compatível. Usa também `-DDEEPSTORE_DIRECT_DOWNLOAD=ON` para descarregar os metadados por HTTPS. Para PS5, `DEEPSTORE_PS5_TORRENT_ARCHIVE` deve apontar para um arquivo estático compilado para a consola com o adaptador, libtorrent e as suas dependências. O pacote inclui apenas os metadados de torrents revistos presentes na pasta `torrents/`. A compilação deste motor para PS5 e o teste real em consola estão pendentes.

Para tentar gerar o SDK HTTPS com mbedTLS, usa `bash build-ps5-https-sdk.sh CURL_SOURCE PS5_SDK MBEDTLS_PS5 OUTPUT`. Fornece fontes extraídas de uma release curl com o script configure e um prefixo mbedTLS já compilado para PS5. Esta receita experimental mantém a validação TLS na app e restringe a compilação aos protocolos necessários. A compilação cruzada e a ligação final em PS5 ainda carecem de validação.

O script `build-ps5.sh` prepara um checkout temporário com uma revisão fixa da toolchain comunitária, inclui o código DeepStore e pede à toolchain um título PS5 com SDL2. Precisa de Linux ou WSL com os pré-requisitos da toolchain e de um identificador PPSA reservado para a DeepStore, sem conflito com outros títulos. Corre `bash build-ps5.sh PPSAxxxxx` com esse identificador. O script só cria o ZIP após verificar que a compilação produziu `eboot.bin` e os metadados de aplicação. [Pré-requisitos da toolchain](https://github.com/drakmor/ps5-native-app-boilerplate/blob/main/docs/GETTING_STARTED.md)

A prévia Windows foi compilada e passou o teste de arranque e navegação. A compilação PS5 e os testes na consola estão pendentes. A prévia contém uma cópia do catálogo. Para regenerar a lista executa `node sync-catalog.mjs`. Se a ordem ou o número de títulos mudar, atualiza também o atlas de capas. As primeiras nove capas são as ilustrações da loja e os restantes itens usam imagens dos autores quando disponíveis. A sincronização da biblioteca, as avaliações e a instalação de outros projetos a partir da própria app ficam por implementar. O ficheiro `ca-bundle.pem` é a lista de autoridades certificadoras fornecida pelo projeto curl para a compilação PS5.

O modelo é o catálogo navegável a partir da consola que a Padrino Store demonstra. [Padrino Store](https://github.com/B4ckd0orl/Padrino-Store) · [SDL2 GameController](https://wiki.libsdl.org/SDL2/SDL_GameControllerOpen)


### Capas dos jogos PS5

A app abre em **Jogos PS5**. Usa Triângulo para mudar de separador. Esta edição usa as capas do catálogo web em formato vertical com a faixa branca e o logótipo PS5. Os jogos sem capa têm uma identificação visual com as iniciais. Os botões no rodapé mostram as ações disponíveis para o comando.

A versão Windows foi compilada e o teste de arranque, carregamento das capas, navegação e abertura da ficha passou. A compilação e os testes em PS5 física continuam por validar.

### Pastas de transferências BitTorrent

A DeepStore usa a pasta de dados da aplicação devolvida pelo SDL. Se o ambiente disponibilizar a variável DEEPSTORE_TORRENT_DIR com um caminho absoluto gravável, a app usa esse caminho. Cada transferência fica numa pasta temporária com o sufixo .partial. Ao voltar a iniciar uma transferência interrompida, o motor volta a verificar os dados existentes. A pasta só passa para o nome final após a verificação de todas as peças.

Segundo a documentação da RecompStore, /data/homebrew/ recebe as pastas de aplicações homebrew já extraídas. É um destino de instalação, separado da pasta de transferências da DeepStore. O motor BitTorrent guarda o ficheiro verificado e a instalação de cada projeto depende do formato e das instruções do respetivo autor.

O painel Transferências BitTorrent mostra até cinco cartões com capa, título, estado, percentagem e seeds ligados. São permitidas cinco transferências simultâneas e um lugar fica disponível quando uma termina ou falha. O motor atual aceita torrents v1 ou híbridos com um único ficheiro de nome simples.

### Banner do jogo selecionado

O banner do catálogo acompanha a seleção na grelha e apresenta o título e uma imagem do jogo. Quando a biblioteca tem um screenshot disponível, a app usa essa imagem. Nos outros casos, apresenta a capa disponível. O botão Cruz ou um clique no banner abre a ficha. A transição respeita DEEPSTORE_REDUCED_MOTION.

### Ecrã e armazenamento

O catálogo e a introdução são desenhados numa textura interna de 3840 × 2160. O compositor ajusta essa imagem ao ecrã. No Windows, o argumento --4k também abre a janela a 3840 × 2160. O ecrã Armazenamento mostra a resolução interna.

Prime L3 no comando ou F5 no teclado para abrir Armazenamento. Usa as setas para escolher uma unidade ou pasta, Cruz para entrar, Quadrado (S no teclado) para guardar o destino e Círculo para voltar. A app atualiza a lista de unidades enquanto o ecrã está aberto. A escolha aplica-se às futuras transferências HTTPS e BitTorrent. Um disco removido precisa de voltar a estar disponível para continuar a usar o destino guardado.

### Preparar ficheiros concluídos

Após verificar todas as peças do torrent, a app prepara o ficheiro numa subpasta de Jogos no destino de transferências. DEEPSTORE_GAMES_DIR pode indicar uma pasta de jogos absoluta já existente. Os formatos aceites são .ffpkg, .exfat, .ffpfs e .ffpfsc. Para RAR de um volume e sem palavra-passe, a app só copia para a pasta Jogos os ficheiros regulares com uma dessas extensões e apaga o arquivo original depois de concluir a preparação. Se a extração falhar ou não houver ficheiros compatíveis, mantém o RAR. Uma subpasta temporária é promovida após preparação completa.

No CMake, DEEPSTORE_BITTORRENT=ON ativa o motor e DEEPSTORE_RAR=ON liga a libarchive. No build PS5, o arquivo indicado em DEEPSTORE_PS5_TORRENT_ARCHIVE tem de ser recompilado com o adaptador atualizado e DEEPSTORE_RAR definido e incluir a libarchive e as dependências para a consola. O leitor de RAR processa dados localmente. Os ficheiros resultantes ficam preparados na pasta Jogos.

### Música e imagens do menu

A faixa Home Menu toca em loop depois da introdução. Abre Opções com L3 ou F5 e usa Triângulo, ou F6 no teclado, para ligar ou desligar a música. A preferência fica guardada entre sessões.

As capas PS5 têm 234 × 312 píxeis na textura e os banners com imagens do jogo têm 960 × 336 píxeis. A imagem do destaque desloca-se lentamente e fica estática com DEEPSTORE_REDUCED_MOTION.

### Pesquisa com comando

No catálogo, prime Quadrado para abrir a pesquisa. Usa o direcional e Cruz para inserir letras. Quadrado apaga a última letra. Em Jogos PS5, Triângulo muda o género. OPTIONS aplica o texto e o filtro e Círculo cancela. No teclado, usa F3 para abrir a pesquisa, Tab para mudar o género e Enter para aplicar.

### Idioma da interface

No primeiro arranque, escolhe o idioma após a introdução. As setas movem a seleção e Cruz ou Enter confirma. A app guarda a escolha. Para a alterar, abre Opções com L3 ou F5 e prime L1 ou Page Up. A interface suporta português, inglês, espanhol, francês, alemão, italiano, neerlandês e polaco. Os títulos mantêm a grafia do catálogo. As descrições usam as traduções do site quando disponíveis.

Os símbolos do comando são desenhados pelo renderizador da app a partir das formas de referência da categoria Buttons on Sony game controllers no Wikimedia Commons.
