# Instalar e testar a DeepStore Native na PS5

A DeepStore é uma aplicação homebrew experimental. Estas instruções partem de uma PS5 que já consegue iniciar aplicações homebrew. Para o primeiro teste, usa a compilação sem rede e o catálogo de demonstração.

## 1. Compilar no computador

Usa Linux e instala as ferramentas base pedidas pelo script de compilação. O script prepara a ferramenta e a base do projeto a partir das dependências indicadas no código e valida a existência de eboot.bin e sce_sys/param.json no resultado.

1. Obtém o código e entra na pasta do repositório.
2. Escolhe um identificador PPSA de desenvolvimento que não esteja já usado na tua instalação. Substitui PPSAxxxxx pelo identificador escolhido.
3. Executa:

```sh
bash build-ps5.sh PPSAxxxxx
```

O ZIP é criado ao lado do script. As opções HTTPS e BitTorrent requerem bibliotecas compiladas para a consola. Consulta o guia técnico para as variáveis e dependências destas compilações.

## 2. Copiar a app

1. Extrai o ZIP no computador e confirma que a pasta da aplicação contém eboot.bin e sce_sys/param.json.
2. Copia a pasta PPSAxxxxx inteira para a localização de homebrew configurada no ambiente da consola. Se esse ambiente já usar /data/homebrew como diretório de aplicações, o resultado fica em /data/homebrew/PPSAxxxxx.
3. Atualiza a lista de aplicações ou regista a pasta através do gestor homebrew que já utilizas. Abre a DeepStore a partir desse gestor.

A localização e a descoberta da app dependem da configuração já existente na consola. Se a app não aparecer, confirma primeiro a estrutura da pasta e que o identificador coincide com o que aparece em sce_sys/param.json.

## 3. Fazer o primeiro teste

- Arranca a app e escolhe um idioma. Fecha e volta a abrir para confirmar que a escolha foi guardada.
- Navega pelas capas com o direcional e abre uma ficha com Cruz.
- Abre a pesquisa com Quadrado, escreve com o comando e confirma com OPTIONS.
- Abre Opções com L3. Verifica a resolução indicada. Usa Triângulo para alternar o som.
- Liga uma unidade USB e confirma se aparece no navegador de armazenamento. Usa ficheiros de teste próprios para validar escrita e transferências.
- Partilha o resultado nas Issues com o modelo da consola, firmware, resolução, commit e passos. Oculta dados pessoais, credenciais e códigos de emparelhamento.

O teste Windows valida a interface. O arranque, o desempenho 4K e os módulos de rede precisam de validação numa PS5 física.
