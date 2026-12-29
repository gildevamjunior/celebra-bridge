# Celebra Bridge

Plugin para o OBS Studio que cria formatos de vídeo adicionais, cada um com composição própria, e transmite para
vários destinos ao mesmo tempo. É controlado pelo aplicativo CELEBRA por um canal local.

Requer o OBS 33.0 ou mais novo, em Windows 64 bits. **Em desenvolvimento.** Não é um produto do OBS Project.

## O que faz

- **Formatos:** cada formato é um canvas do OBS com cena própria. Usa as fontes que já existem no OBS, com posição e
  corte próprios. Nada é gravado na coleção de cenas.
- **Destinos:** cada um tem conexão, estado e métricas separados. Se um cai, os outros continuam, e ele tenta voltar
  até alguém parar. Destinos com o mesmo formato e a mesma taxa dividem o encoder.
- **Prévia:** imagem pequena do último quadro de cada formato.

O FPS é sempre o do OBS, ou uma fração inteira dele.

## Canal local

Um named pipe com nome sorteado, acessível só ao usuário atual. O endereço e um token ficam em
`%LOCALAPPDATA%\Celebra\bridge.json`. O primeiro pedido é `{"token": "..."}`; depois, uma linha JSON por pedido:

| `cmd` | Campos | Efeito |
| --- | --- | --- |
| `hello` | | Versões, FPS, tamanho e encoders |
| `status` | | Estado de saídas, formatos e do OBS |
| `sources` | | Cenas e fontes com vídeo |
| `format.apply` | `config`: `id`, `width`, `height`, `items` | Cria ou altera um formato, inclusive no ar |
| `format.remove` | `target` | Remove um formato parado |
| `output.start` | `config`: `id`, `format`, `server`, `key`, `bitrate`, `encoder`, `fps_divisor` | Inicia um destino |
| `output.stop` | `target` | Para um destino |
| `preview` | `target`, `width` | Imagem RGB em base64 |

As chaves de transmissão ficam só na memória, e apenas enquanto o destino está em uso. Elas não vão para o log.

## Compilar e testar

No Windows, com as Build Tools do Visual Studio: `.\build.ps1` e `.\tests\windows.ps1`.

Em Linux, o `Makefile` compila o teste de ponta a ponta. Ele usa o libobs real, sem interface, e servidores RTMP locais:

```
make linux OBS_SRC=... OBS_BUILD=... FF=...
MEDIAMTX=... xvfb-run -a python3 -I tests/test_bridge.py
```

## Licença

GPL-2.0-or-later. Veja `LICENSE`.
