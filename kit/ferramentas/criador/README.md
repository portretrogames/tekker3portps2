# Criador comum dos ports (kit 0.13.0)

O padrão de todos os ports para entregar o jogo: **a mesma lógica** monta

- a pasta **`APPS/<PASTA>`** (ELF, `title.cfg`, LEIA-ME e os arquivos do jogo) — OPL, aba Aplicativos, ou wLaunchELF;
- a **ISO para o OPL** (`CD/<ID>.<Nome>.iso`, ou `DVD/` acima de 700 MB): `SYSTEM.CNF` + o ELF + os arquivos do jogo;
- ou os dois,

em dois lugares:

| onde | quem usa | como |
|---|---|---|
| `Criar_<Jogo>_PS2.html` (um arquivo só) | o jogador | escolhe a cópia dele, o formato, e grava no pendrive (Chrome/Edge) ou baixa ZIP/ISO |
| `criar.js` (Node) | os agentes, o `make pacote` | mesma coisa pela linha de comando; sem o jogo, só o pacote do port |

Veio do Criador do Tekken 3 (pasta + ZIP por fatias, arquivos grandes sem ler inteiros) e do Gravador do Super
Mario World (ISO com a arrumação do pycdlib, testada no OPL). Nada sai do computador.

## Arquivos

| arquivo | o que é |
|---|---|
| `nucleo.js` | CRC32, pedaços de arquivo, ZIP e ISO9660 em Blob de fatias, `arquivosParaGravar({cfg, modo, elf, leiaMe, jogo})` |
| `modelo.html` | a página (3 passos: escolher a cópia, formato + gravar/baixar, como jogar) |
| `montar_criador.py` | monta o HTML: núcleo + `jogo.js` do port + ELF (base64) + LEIA-ME + `criador.json` |
| `abertura/` | a abertura em 640x448 feita no navegador (0.72.0) |
| `criar.js` | o criador no PC (`node criar.js --help`) |
| `testar.js` | testes sem jogo de verdade (pasta, ISO lida de volta e pelo pycdlib, ZIP pelo zipfile, criar.js, HTML) |

## O que o port fornece

**`criador.json`** (ex.: `ps2/criador/criador.json` do Tekken 3):

```json
{ "titulo": "Tekken 3", "title_cfg": "Tekken 3 (port nativo)", "nome_arquivo": "Tekken3",
  "pasta": "TEKKEN3", "elf": "tekken3.elf",
  "iso_id": "TEKN_003.01", "iso_nome": "Tekken 3 (port nativo)", "iso_volume": "TEKKEN3_PS2",
  "site": "https://...", "issues": "https://.../issues/new?template=erro.yml",
  "aviso_legal": "Tekken 3 © Bandai Namco ... Este arquivo não contém o jogo ..." }
```

Obrigatórios: `titulo`, `pasta` (A-Z, 0-9, _), `elf`, `iso_id` (`ABCD_000.01`: é o nome do ELF dentro da ISO e o
ID que o OPL mostra; um por port, nunca o ID do jogo original), `iso_nome`. Opcionais: `title_cfg`,
`nome_arquivo`, `iso_volume`, `iso_vmode` (`NTSC`), `iso_ordem` (0.24.0: lista de nomes cujos dados vão primeiro no
disco, nessa ordem, ex. `["TEKN_003.01", "TEKKEN3.BIN"]`; a pasta da ISO continua em ordem de nome), `leia_me`, `site`, `issues`, `aviso_legal`.

**Edições (0.66.3, opcional):** o mesmo port com mais de um ELF (ex.: inglês e português). No `criador.json`:
`"edicoes": [{"id": "en", "nome": "Inglês", "descricao": "..."}, {"id": "pt", "nome": "Português", "iso_nome": "...", "title_cfg": "..."}]`.
A primeira é a do `--elf`; as outras vão em `montar_criador.py --edicao pt=jogo_pt.elf` e a página mostra a escolha no passo 2.
No PC: `criar.js --edicao pt --elf jogo_pt.elf`. Pasta, `iso_id` e save são os mesmos. Cada ELF soma ao tamanho do HTML.

**Abertura em 640x448 (0.72.0, opcional):** só para port compilado com `KIT_VIDEO640`. No `criador.json`:
`"abertura": {"arquivo": "TEKKEN3.BIN", "inicio": 232356, "quadros": 1950, "largura": 256, "altura": 224, "adiante_kb": 2540}`
(o arquivo do port que tem o STR, o setor onde ele começa, quantos quadros, o tamanho da imagem e quanto o anel do port guarda).
A página ganha uma caixa no passo 2 e faz o vídeo no navegador do jogador, a partir do disco dele; sem placa de vídeo (WebGPU),
com erro ou com "Pular", vai a abertura original. Soma ~4 MB ao HTML. Como funciona: `abertura/LEIA-ME.md`.

**`jogo.js`** — define `JogoCriador` (e `module.exports` para o Node) com:

- `conferir(arquivos, progresso)` → `{arquivos: [{nome, pedaco | dados, crc, naIso?}], itens: [{classe: 'ok'|'warn', html}]}`.
  Recebe `File`s (ou `{name, size, slice}`), reconhece a cópia, confere (CRC, SYSTEM.CNF, tamanho...) e diz o
  nome de cada arquivo como o runtime procura (ex.: `TEKKEN3.BIN`). Use `CriadorNucleo.pedaco/ler/crcPedaco`
  para não ler o arquivo inteiro. Erro: `throw` com `codigo`;
- `explicaErro(e, esc)` → HTML da mensagem;
- `textoEscolha` (HTML do passo 1) e `aceitar` (ex.: `.bin,.cue`).

Exemplo: `ps2/criador/jogo.js` do Tekken 3 (faixas do disco PS1). Para SNES: um ZIP/.sfc com CRC (o Gravador do Mario
tem o `conferirRom` que dá para trazer).

## O runtime precisa achar o jogo nos dois lugares

- **pasta APPS:** ao lado do ELF (`mass:/APPS/<PASTA>/`), como já era;
- **ISO:** o ELF roda como `cdrom0:\<iso_id>;1` e acha os arquivos em `cdrom0:\NOME;1`. A camada PS1 (`ps1/cdrom.c`,
  `ps1/som.c`) já tenta `NOME;1` quando a pasta é `cdrom...` (0.13.0); a camada SNES lê a ROM do `cdrom0:` desde o
  0.6.0. O OPL refaz a emulação do disco quando o ELF reinicia o IOP (`kit_arm_preparar`). Não espere o pendrive
  quando `argv[0]` começa com `cdrom` (o Tekken V62 faz assim).

## Uso no port

```make
CRIADOR := ../kit/ferramentas/criador
pacote: all
	node $(CRIADOR)/criar.js --config criador/criador.json --elf build/jogo.elf --leia-me pacote/LEIA-ME.txt \
	    --modo app --destino build/pacote
	python3 $(CRIADOR)/montar_criador.py --config criador/criador.json --jogo-js criador/jogo.js \
	    --elf build/jogo.elf --leia-me pacote/LEIA-ME.txt --versao V1 --saida build/pacote/Criar_Jogo_PS2.html
iso: pacote   # teste: a ISO tem o jogo, nunca no git nem no GitHub
	node $(CRIADOR)/criar.js --config criador/criador.json --elf build/jogo.elf --modo iso \
	    --destino "../../ELF OU ISO TESTE" --jogo-js criador/jogo.js ../../ROM/<arquivos do jogo>
```

Testes: `node kit/ferramentas/criador/testar.js` (o núcleo), `testar_abertura.js` (a abertura em 640x448) e `node kit/ferramentas/criador/testar_jogo.js
<pasta criador do port> [arquivos do disco]` (a parte do jogo, igual para todo port: lê o `criador.json` e o
`jogo.js`; com o disco de verdade confere o jogo). No `jogo.js`, `T1 = 0` quer dizer "qualquer cópia": vale o
SYSTEM.CNF, não o tamanho (é o caso do Crash). A ISO roda no PCSX2 com `rgforge pc arquivo.iso`.
