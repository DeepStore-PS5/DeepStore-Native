# DeepStore Native

Uma app homebrew experimental para PS5, com interface em 4K, catálogo navegável pelo comando e oito idiomas. O projeto usa C, C++ e SDL2 e inclui uma pré-visualização para desktop.

## Ajuda-nos a testar

Se tens uma PS5 com um ambiente homebrew já configurado ou um computador com SDL2, experimenta o catálogo de demonstração e abre uma Issue com o resultado. Também são bem-vindos PRs para corrigir o foco do comando, melhorar as traduções, afinar a renderização e testar a compatibilidade de armazenamento.

No relatório, inclui a versão da app ou o commit, plataforma, resolução, passos para reproduzir, resultado esperado e resultado observado. Se testares na PS5, inclui o firmware e a localização testada, SSD interno ou USB. Remove emails, códigos de emparelhamento, credenciais e endereços de rede dos anexos.

- [Manual de instalação e primeiros testes](INSTALL-PS5.md)
- [Guia técnico e opções de compilação](README-TECH.md)

## Compilar no computador

Instala CMake e o pacote de desenvolvimento SDL2 2.0.18 ou posterior.

```sh
cmake -S . -B build
cmake --build build --config Release
```

Abre o executável no diretório de saída. Usa `--smoke-test` para testar o arranque e `--4k` para abrir uma janela 3840 × 2160. O framebuffer interno da app é 4K por predefinição.

## Âmbito desta edição

O catálogo público usa três jogos fictícios, capas de demonstração e um cliente de conta sem configuração de produção. Também inclui o código dos transportes HTTPS e BitTorrent e da preparação de arquivos. Cada módulo é compilado opcionalmente e pode ser testado com conteúdo autorizado. A música distribuída neste repositório é uma faixa silenciosa de teste. Os componentes incluídos mantêm os respetivos avisos de licença.
