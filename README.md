<h1 align="center">Orbis XEMU</h1>
<p align="center">xemu, o emulador do Xbox original, no PS4 (jailbreak + GoldHEN). Repositório único: nada de código externo.</p>

> **Estado:** experimental e lento (veja [docs/xemu-ps4-README.md](docs/xemu-ps4-README.md): Crash Bandicoot 8-18 fps,
> Halo 2 2-15 fps). A base é o **xemu-ps4 v00.27** de iHaiDeeZ, o último estado do projeto original.

## O que é este repositório

Tudo o que o v00.27 pedia de fora está aqui dentro:

| Pasta | O quê |
|---|---|
| `patches/` | o patch do PS4 sobre o xemu upstream (`BASE.txt` diz qual commit) |
| `port/`, `aot/`, `scripts/` | o port, o código traduzido antecipadamente (AOT), ferramentas e scripts de build |
| `kit/` | o **ps4-kit** (runtime do PS4, Mesa/RADV + 32 patches, toolchain clang 21 + libc++ 21, empacotamento). Antes era um repositório separado |
| `sce_sys/` | ícone e fundo do app ("Orbis XEMU") |
| `build.sh` | o comando único |

O que mudou em relação ao v00.27 + ps4-kit separados:
- o sysroot e o Mesa são construídos **do zero** (antes o kit copiava um sysroot pronto de outro projeto, o Vita3K);
- `zlib` ganhou receita própria (`scripts/build-deps.sh`), e o suporte a `/net` (SMB/NFS) ficou **desligado**
  (`port/CMakeLists.txt`), porque libsmb2/libnfs vinham do mesmo sysroot de outro projeto e o xemu não usa;
- um `build.sh` na raiz roda tudo, e funciona do Git Bash chamando o WSL;
- nome no PS4: **Orbis XEMU**, com o logo próprio (`sce_sys/icon0.png` 512x512 e `pic1.png` 1920x1080). O Title ID continua `XEMU00001`, então
  instala por cima do xemu-ps4 e mantém `/data/xemu`.

- **menu próprio**: lista de jogos no estilo do Orbis Eden / Orbis Kyty (barra de título, linha selecionada, rodapé com
  botões e créditos) nas cores do Xbox clássico, com a capa do jogo ao lado, e uma tela de configurações em grupos
  (jogo, vídeo, áudio, desempenho, avançado, sistema) com a explicação de cada opção. Fica em `menu/ui-ps4/`
  (`ps4-theme.h`, `ps4-launcher.cc`, `ps4-hud.cc`) e o `build.sh xemu` copia por cima dos arquivos do porte
  (`scripts/apply-menu.sh`). Para mudar cores, textos ou layout, edite esses arquivos.

## Compilar (Windows: Git Bash + WSL2)

Pré-requisitos, uma vez:
1. **WSL2 com Ubuntu** (`wsl --install -d Ubuntu` no PowerShell). Com pouca RAM (8 GB ou menos) crie
   `C:\Users\<você>\.wslconfig` com `[wsl2]`, `memory=6GB`, `swap=16GB` e rode `wsl --shutdown`.
2. No Ubuntu: `sudo apt install -y git curl perl python3 python3-venv python3-pip python3-pil cmake ninja-build pkg-config build-essential xz-utils unzip zip flex bison glslang-tools wget lsb-release software-properties-common gnupg`
   e o clang 21: `wget https://apt.llvm.org/llvm.sh && chmod +x llvm.sh && sudo ./llvm.sh 21 && sudo apt install -y lld-21 llvm-21`.
3. O **OpenOrbis do PacBrew** em `/opt/pacbrew/ps4/openorbis` (com o pacote `libsamplerate`).

Depois, no Git Bash, na pasta do repositório (de preferência em `C:` sem espaços no caminho):
```bash
bash build.sh doctor        # diz exatamente o que falta
bash build.sh all 00.27     # compila TUDO e gera out/Orbis-XEMU-v00.27.pkg  (horas na primeira vez)
bash build.sh upload        # manda o .pkg mais novo ao PS4 por FTP (192.168.0.90; PS4_HOST=ip para mudar)
```
Se uma etapa falhar, corrija e rode o mesmo comando: o que já terminou é pulado (`FORCE=1` refaz). Logs em
`~/xemups4-build/logs/` dentro do WSL. Etapas avulsas: `seed`, `libcxx`, `mesa`, `clone`, `deps`, `xemu`, `pkg`, `status`.

No Linux/WSL direto é o mesmo (`bash build.sh all`); só o `upload` deve ser feito pelo Windows (envios feitos de
dentro do WSL são desfeitos pelo PS4).

## Usar no PS4

Instale o `.pkg` com o Package Installer do GoldHEN; BIOS, imagem de disco e jogos em `/data/xemu/` (veja
[docs/xemu-ps4-README.md](docs/xemu-ps4-README.md), seção *Getting started*). Você traz o seu BIOS, o seu HDD e os seus jogos.

## Créditos e licença

- **xemu-ps4** por iHaiDeeZ (a base deste repositório, v00.27) e o **ps4-kit** do mesmo autor (`kit/`).
- **xemu** (xemu-project) e **QEMU**; **Mesa/RADV**; **SDL3**; **OpenOrbis**; **PacBrew**.
- GPL-2.0, como o xemu: veja `LICENSE` (e `kit/LICENSE`).
