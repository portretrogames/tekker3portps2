# A abertura em 640x448, feita no navegador do jogador

A página do criador lê o vídeo de abertura do disco do próprio jogador, melhora e grava na cópia que vai no port. Nada do jogo sai
do computador dele nem entra no GitHub. Ligar num port: `"abertura"` no `criador.json` (ver o README da pasta de cima) e
`KIT_VIDEO640` no ELF.

- `disco.js`: lê o STR (versões 2 e 3) e grava o MPEG-2 nos mesmos setores. É o `ps1/ferramentas/troca_video640.c` em JavaScript:
  com o mesmo `.m2v` os dois dão o mesmo disco, byte a byte.
- `rede.js`: roda a `realesr-general-x4v3` na placa de vídeo, por WebGPU, sem biblioteca. Da rede entra só o detalhe fino, a 60%; o
  tom é o do original (`misto`).
- `mpeg2.js`: converte para MPEG-2 em duas passadas, no limite do que o disco entrega a cada quadro.
- `abertura.js`: junta tudo. Sem placa de vídeo no navegador, com erro ou com "Pular", o port sai com a abertura original.

Por que não a `realesrgan-plus-x4`, usada na cópia feita à mão no Tekken 3: pelo navegador, numa RTX 3060 Ti, ela é 30 vezes mais lenta
(4,9 s contra 0,17 s por imagem de 480x224): mais de uma hora na abertura inteira do Tekken 3, contra 4 minutos.

Origem: criador do Yu-Gi-Oh (01/01/2027), que tem a própria cópia, com outra rede e quadros do meio. Licença da rede: `LICENCAS.txt`.
Teste automático do Chrome só em tela virtual (`env -u WAYLAND_DISPLAY xvfb-run -a`): na área de trabalho já derrubou o GNOME.
