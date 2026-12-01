# music-visualizer

*[Read in English](README.md)*

Um visualizador de música em tempo real no estilo Milkdrop, escrito em C17 para a
disciplina de Computação Gráfica (SIN5014). A regra da disciplina é o cerne do projeto:
**o rasterizador, o pipeline 3D e os efeitos de imagem são todos escritos do zero**. O SDL3
só abre a janela, entrega os pixels prontos a ela e toca o áudio; o ffmpeg só decodifica e
codifica. Não há OpenGL, nem engine, nem biblioteca de imagem.

![Quatro das onze cenas](docs/images/scene-presets.jpg)

*Quatro das onze cenas, como o programa as desenha: a cúpula facetada, a superfície de
ondas estacionárias, a fita de forma de onda e espectro, e uma explosão radial da forma de
onda — todas já com o rastro de feedback e a deriva de matiz da cadeia de efeitos.*

## Como executar

```sh
visualizer [faixa.mp3]                  # toca uma faixa e mostra a visualização
visualizer --mpd                        # acompanha o que o mpd estiver tocando
visualizer faixa.mp3 --render saida.mp4 # grava um vídeo em vez de abrir uma janela
```

| Opção | O que faz |
|---|---|
| *(posicional)* | A faixa a tocar e analisar. Sem ela a visualização continua rodando, sobre um pulso ocioso embutido. |
| `--model arquivo.obj` | Mostra essa malha em vez de alternar entre as cenas. |
| `--seed N` | Fixa quais cenas aparecem e em que ordem, para repetir uma execução exatamente. |
| `--mpd` | Pega a música do [mpd](https://www.musicpd.org/) em vez de tocá-la. `MPD_HOST` / `MPD_PORT` dizem onde (padrão `127.0.0.1:6600`). |
| `--fifo PIPE` | O pipe nomeado em que a saída `fifo` do mpd escreve. Só vale com `--mpd`; o padrão é `$XDG_RUNTIME_DIR/mpd-fifo/mpd.fifo`. |
| `--render saida.mp4` | Renderiza cada quadro para um vídeo, com o áudio da faixa junto, na velocidade que a máquina aguentar, sem janela e sem dispositivo de áudio. Exige uma faixa. |

A janela entende quatro teclas: `N` próxima cena, `W` wireframe, `C` liga e desliga a capa
do álbum ao fundo, `Esc` sai. Um `--render` não abre janela, então não tem nenhuma delas.

**Tocar** e **renderizar** terminam quando a música acaba. **Acompanhar** não: mpd parado,
pausado ou inacessível cai na animação ociosa, e a conexão é refeita.

### Acompanhando o mpd

Ao acompanhar, o socket do mpd é lido quatro vezes por segundo para saber *o que* está
tocando (e os bytes da capa), e a saída `fifo` do mpd é esvaziada **a cada quadro** para
pegar o som em si. Nenhum arquivo de música é aberto, então trocar de faixa, buscar uma
posição ou fazer crossfade não custa nada — um pipe não tem cursor a manter sincronizado.
Meio segundo sem nada chegando é tratado como silêncio e volta para a animação ociosa.

O mpd precisa de um bloco de saída a mais no seu próprio `mpd.conf` (o mpd roda todas as
saídas ao mesmo tempo, então isso não atrapalha a reprodução). O formato é fixo porque
amostras cruas não carregam cabeçalho:

```
audio_output {
    type "fifo"
    name "visualizer"
    path "/run/user/1000/mpd-fifo/mpd.fifo"
    format "44100:16:2"
}
```

A partir do contêiner de desenvolvimento isso também exige `--network=host` (o mpd escuta
em loopback) e o *diretório* que contém o fifo montado via bind (um pipe é um arquivo, e
montar o diretório sobrevive ao mpd recriar o pipe). Nada disso pertence a este
repositório: coloque em `.devcontainer/local/extra.json` (ignorado pelo git, mesclado por
último) e rode `make dev-rebuild`.

```json
{
  "runArgs": ["--network=host"],
  "mounts": [
    "source=${localEnv:XDG_RUNTIME_DIR}/mpd-fifo,target=/tmp/xdg/mpd-fifo,type=bind"
  ]
}
```

## Compilação

O host só precisa de podman e [mise](https://mise.jdx.dev); gcc, SDL3, ffmpeg e
clang-format vivem no contêiner de desenvolvimento, que monta os sockets Wayland e
PulseAudio do host para que janela e áudio funcionem.

```sh
mise install     # ferramentas de host fixadas
make dev-up      # cria ou inicia o contêiner
make dev-shell   # bash dentro dele
```

| Alvo | O que faz |
|---|---|
| `make` | Build de debug com ASan/UBSan → `build/debug/visualizer` |
| `make run` | Compila em debug e executa (`MUSIC=faixa.m4a`, `MODEL=arquivo.obj`) |
| `make run watch` | Recompila e reinicia a cada mudança em `.c`/`.h` |
| `make test` | Compila e roda todos os `*_test.c` |
| `make test IMAGES=1` | O mesmo, e ainda grava cada caso de teste e o quadro estabilizado de cada cena em `build/images/*.ppm` |
| `make bench` | Os `*_benchmark_test.c` com `-O2`, com tempos por cenário |
| `make flamegraph` | uftrace + inferno → `build/flame/*.svg` |
| `make ci` | Checagem de formatação + build com `-Werror` + testes — a definição de pronto |
| `make release` | Build otimizado → `build/release/visualizer` |
| `make image` | Imagem de runtime distroless (rodar no host) |
| `make dev-up` / `dev-shell` / `dev-down` / `dev-rebuild` | Ciclo de vida do contêiner (host) |

`git config core.hooksPath .githooks`, uma vez por clone, faz cada commit rodar `make ci`
num contêiner limpo contra os arquivos **no stage**.

## Como funciona

Os fontes ficam na raiz do repositório, uma pasta por módulo, e as dependências apontam
numa direção só: `math/` → `draw/` → `core/` → `effects/` e `scenes/` → `app/` → `main.c`.
O `platform/` é a única porta para o mundo externo, e o `main.c` é o único arquivo ligado
ao SDL — é por isso que todos os outros módulos também são compilados nos binários de teste
sem SDL nenhum.

### 1. Pixels, linhas e triângulos (`draw/`)

O framebuffer é um vetor plano de `largura × altura` cores de 32 bits, com uma
profundidade ao lado de cada pixel. `Draw_Line` é Bresenham: só inteiros, um passo por vez
ao longo do eixo mais longo. Triângulos preenchidos vêm de duas formas — por scanline, e
por uma varredura da caixa envolvente que fica com os pixels cujas coordenadas
baricêntricas são todas positivas e interpola a profundidade *e* o brilho a partir dos três
vértices. Limitar essa caixa ao quadro é todo o recorte de que um rasterizador por caixa
envolvente precisa, então um triângulo pode passar de qualquer borda e só a parte visível é
desenhada.

![Wireframe contra preenchido e sombreado](docs/images/wireframe-vs-gouraud.jpg)

*A mesma malha OBJ duas vezes. À esquerda: wireframe (`W`) — cada aresta de triângulo é uma
linha de Bresenham. À direita: os mesmos triângulos preenchidos com o z-buffer ligado e
sombreados por vértice, de modo que a superfície parece curva em vez de facetada.*

### 2. Profundidade

`Framebuffer_PutPixelDepth` só escreve um pixel quando ele está mais perto do que o que já
estava ali, então as faces podem ser desenhadas em qualquer ordem e a mais próxima
sobrevive.

![Faces na ordem do arquivo contra o z-buffer](docs/images/zbuffer-before-after.jpg)

*À esquerda: triângulos desenhados na ordem em que o arquivo OBJ os lista, de modo que o
fundo do bule pinta por cima da frente. À direita: o mesmo quadro com o z-buffer ligado.*

### 3. Malhas e transformações (`mesh/`, `math/`)

`Model_ParseWavefrontObj` lê vértices e faces, convertendo em leque qualquer face com mais
de três vértices, e `Model_FitToUnitBox` centraliza e escala a malha para dentro de
`[-1, 1]³`, de modo que um modelo em qualquer unidade encare a mesma câmera. Uma normal por
vértice é somada a partir das faces que se encontram ali — as do próprio arquivo são
ignoradas, já que a maioria dos OBJs não tem nenhuma, e as normais das faces ficam
deliberadamente sem normalizar, para que cada face conte por quanta superfície ela de fato
tem.

`math/mat4.h` fornece escala, translação, rotação e uma perspectiva destra, compostas com
`Mat4_Multiply`. Duas matrizes descem pela árvore de cena em vez de uma, porque a
iluminação precisa da posição do modelo no mundo por si só: depois que a projeção é
multiplicada, a transformação de mundo não pode mais ser recuperada. O brilho é um piso
ambiente mais a lei do cosseno de Lambert, calculado por vértice e interpolado pela face —
sombreamento de Gouraud.

### 4. Escutando (`core/features.c`)

O ffmpeg decodifica um mp3, m4a ou wav em um float por amostra, mono a 44,1 kHz. Cada
janela de 1024 amostras entre o quadro anterior e o cursor de reprodução é medida — não uma
por quadro, o que a 30 fps pularia um terço da faixa e perderia qualquer batida que caísse
no vão. Cada janela recebe uma janela de Hann nas pontas e passa por uma FFT radix-2; as
magnitudes são somadas em graves (20–250 Hz), médios (250–4000) e agudos (4000–16000).

Uma banda reporta **o quão alta ela está em relação à própria média recente**, não quanta
energia carrega: energia não tem escala, então uma medida absoluta fica grudada no topo
numa masterização alta e nunca se mexe. Medida contra a própria história, uma banda marca
cerca de 0,5 ao longo de música estável de qualquer volume e sobe rumo a 1 numa pancada.
Uma janela cuja energia de graves fica 1,5× acima do último segundo é uma batida, e só a
primeira janela assim conta. Como um quadro é curto demais para se ver, a batida também
alimenta uma envoltória que cai pela metade a cada 120 ms: `beat` para decisões tomadas uma
vez, `beatPulse` para qualquer coisa que se mexa.

![Forma de onda e espectro](docs/images/waveform-and-spectrum.jpg)

*A cena `ribbon` desenhando a análise diretamente: a linha viva no meio é a janela de
amostras, a faixa abaixo dela são as magnitudes da FFT bin a bin, e a cor em volta das duas
é o rastro que a cadeia de efeitos deixa a cada quadro.*

### 5. Cenas (`core/scene.c`, `scenes/`)

Uma cena é uma **árvore de nós**, e é dado: quem chama é dono de cada nó, normalmente como
vetores estáticos, então `core/scene.c` não aloca nada e a renderização nunca escreve num
nó. Um nó carrega uma pose de repouso, conteúdo opcional e filhos, e a transformação de
cada nó é multiplicada na do pai, de modo que mover um pai move tudo abaixo dele. Existem
quatro tipos: `GROUP` (só uma transformação), `MODEL` (uma malha OBJ), `SURFACE` (uma
função de `u`, `v` e dos parâmetros do quadro, avaliada sobre uma grade e emitida como dois
triângulos por célula, sem malha no meio) e `WAVEFORM` (a janela de amostras ou o espectro
passados por uma função à escolha de quem chama, desenhados como polilinha ou como pontos).

O áudio chega à cena como **dado, não como código**. Cada nó carrega uma tabela de vínculos
que calculam `valor = offset + ganho * fonte`:

```c
static const SceneBinding MESH_BINDINGS[] = {
    {SCENE_SOURCE_BASS,       SCENE_TARGET_SCALE_XYZ,  0.5f, 0.9f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_POSITION_Y, 0.25f, 0.0f},
    {SCENE_SOURCE_SECONDS,    SCENE_TARGET_ROTATION_Y, 0.6f, 0.0f},
};
```

As fontes são `SECONDS`, `BASS`, `MID`, `TREBLE`, `BEAT`, `BEAT_STRENGTH` e `BEAT_PULSE`;
os alvos são os eixos de escala, rotação e posição. A câmera é controlada pelo mesmo tipo
de tabela, com distância, inclinação e campo de visão como alvos. Reajustar um visual é
editar uma tabela; um nó que precise de mais pode definir um callback `Animate`, que roda
depois dos vínculos e enxerga o que eles escreveram.

Um **preset de cena** reúne a árvore, a câmera e o movimento que a cadeia de efeitos deve
aplicar — essa última parte importa, porque um preset do Milkdrop é tanto sobre como o
quadro se move quanto sobre o que é desenhado nele:

```c
typedef struct {
    float zoomRate;        // quanto do quadro é empurrado para fora por quadro
    float spin;            // radianos por quadro em torno do pivô
    float pivotX, pivotY;  // 0 é o meio, -1 e 1 as bordas
    float driftX, driftY;  // deslocamento constante, em frações do quadro
    float fade;            // brilho perdido por quadro
    int   blurPasses;      // 0 nítido, 1 suave, 2 mais suave
    float paletteDrift;    // voltas de matiz por segundo entre batidas
    float audioGain;       // quanto a música modula o movimento
} VisualKnobs;
```

Os nomes são do Geiss, mas estes são **quantidades, não absolutos**, então uma struct toda
zerada quer dizer "deixe o quadro em paz" — o `zoom` do Milkdrop é `1 + zoomRate` e o seu
`decay` é `1 - fade`. Uma struct em C é inicializada com zeros em uma dúzia de lugares, e
um zero que significasse "dar zoom até virar um ponto" seria uma armadilha.

São onze, uma por categoria da coletânea
[cream-of-the-crop](https://github.com/projectM-visualizer/presets-cream-of-the-crop) do
projectM, construídas com a técnica do
[guia de autoria de presets](https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html)
do Geiss. **Nenhuma é a porta de um arquivo `.milk` específico**: um preset do Milkdrop é
um cabeçalho de parâmetros mais equações por quadro mais shaders HLSL, e este programa não
tem equivalente para os shaders. O que se transporta é o cabeçalho de parâmetros e a ideia
de cada família.

| Cena | Categoria | O que é |
|---|---|---|
| `ribbon` | Waveform | O som acima, seu espectro abaixo, desenhados aditivamente |
| `ring` | Dancer | A forma de onda enrolada num círculo que respira com os graves |
| `lissajous` | Drawing | Uma figura lenta que o som empurra, deixada acumular num rastro longo |
| `dome` | Geometric | Um hemisfério facetado que os graves inflam |
| `ripples` | Reaction | Uma superfície de ondas estacionárias, uma por banda, cruzando-se |
| `spiral` | Hypnotic | Um anel pequeno que o zoom puxa para um túnel sem fim |
| `nest` | Fractal | Um contorno, com zoom forte o bastante para que suas próprias cópias se aninhem dentro dele |
| `motes` | Particles | Um campo de pontos que sobem, dão a volta e são empurrados pelo som |
| `twinkle` | Sparkle | Pontos posicionados pelo espectro, cada um cintilando com sua própria banda |
| `rays` | Supernova | Raios saindo do centro, cada um do tamanho do som sob ele |
| `octahedron` | Solid | Um sólido iluminado girando em dois eixos, inflado pelos graves |

Uma é sorteada e mantida por **16 segundos mais até 10 a mais** (sorteados por cena a
partir da mesma semente); depois disso a troca espera a próxima batida, para cair junto com
a música — essa variação aleatória é a maior razão pela qual os shows do Milkdrop nunca
parecem agendados. Uma pancada forte o bastante corta antes: as três bandas somadas
passando de 2,2 de um máximo de 3,0 trocam a cena na hora, e o limiar então dobra e vai
cedendo aos poucos, para que um refrão alto dê uma troca e não trinta.

### 6. A passada Milkdrop (`effects/`)

Antes de qualquer coisa ser desenhada, o quadro é construído a partir do anterior, por uma
cadeia de três plugins rodados em ordem sobre o quadro anterior:

- **`feedback.c`** descobre, para cada pixel, de onde ele veio no quadro anterior — com
  zoom em torno do centro e um pouco girado —, amostra esse ponto bilinearmente e o
  escurece. Os graves abrem o zoom, os médios o giram e uma batida chuta os dois.
- **`blur.c`** suaviza o resultado com duas passadas de três toques, que é o que transforma
  uma pilha de cópias nítidas num brilho difuso.
- **`palette.c`** gira o matiz do quadro inteiro, de forma constante conforme a deriva da
  cena e com um salto a cada batida.

Depois a cena é desenhada por cima, de modo que a geometria nova fica nítida enquanto o
rastro que ela deixa é o que se deforma e se apaga.

![Feedback, zoom, blur e decaimento](docs/images/feedback-warp-blur.jpg)

*O que a cadeia acrescenta. À esquerda: uma cena de forma de onda com a cadeia completa —
cada quadro é o anterior com zoom, giro, blur e escurecimento, então a linha deixa um
rastro que respira. À direita: uma cena de túnel, em que um anel pequeno mais um zoom
constante são todo o efeito de profundidade.*

Os efeitos são plugins: o núcleo é dono de um descritor de quatro funções (`name`,
`Create`, `Render`, `Destroy`), `PluginChain` guarda um estado por plugin e os roda em
ordem, e `effects/registry.c` é o único arquivo que nomeia os efeitos concretos. Um plugin
só recebe o seu `FrameContext` — os parâmetros do quadro mais o framebuffer anterior —, que
é por que um efeito pode ser testado entregando a ele dois framebuffers e uma struct. O
registro é estático: um vetor, sem `dlopen`.

### 7. A capa do álbum

A capa da faixa é desenhada pelo `sprite.c` com um peso fixo de um quarto, escalada para
preencher o quadro, e fica no slot de **overlay** do pipeline — rodado depois da cena,
sobre uma cópia que nunca volta para o feedback. A distinção é todo o projeto: qualquer
coisa dentro da cadeia é aplicada de novo sobre a própria saída deformada a cada quadro,
então um fundo de um quarto de opacidade cobrindo tudo se acomoda em cerca de quatro
quintos e estoura a imagem em branco. A proteção contra estouro em
`scenes/registry_test.c` pega exatamente isso. A capa não é um botão da cena — ela pertence
à faixa, então toda cena a usa, e `C` a desliga.

![A capa como fundo](docs/images/cover-backdrop.jpg)

*O mesmo quadro sem a capa e com ela. A capa preenche o quadro atrás da cena com um quarto
de peso, que é também por que ela tem uma tecla só para si.*

A capa também dá as *cores* ao quadro. `Image_Palette` conta os pixels da capa em grupos
pelos três bits mais altos de cada canal — 512 grupos, grosseiro o bastante para que um céu
inteiro conte como uma cor — e toma os quatro mais cheios como suas próprias médias. Essa
paleta é tirada uma vez por faixa, e o `palette.c` então puxa cada pixel um décimo do
caminho por quadro rumo à entrada mais próxima dele **em brilho, no próprio brilho do
pixel**: um pixel muda de cor sem ganhar luz. Essa última parte é o que torna isso seguro
dentro do laço de feedback, onde misturar direto rumo à entrada deixava uma capa toda
branca levar uma cena ao branco. Como a resposta depende apenas do brilho de um pixel, as
256 são calculadas uma vez por quadro e a passada vira uma consulta a tabela.

### 8. O orçamento do quadro

A deformação e o blur tocam todos os pixels. Medidos a 1024×768 no build de release, custam
28 ms e 15 ms — muito acima dos 33 ms que um quadro a 30 fps permite. A **512×384** a
cadeia inteira custa cerca de 13 ms (deformação 7, blur 3,7, giro de matiz 2, mais cerca de
2 ms para a tintura da capa, cada um pulado de vez quando o quadro não pede), então é nesse
tamanho que o quadro é renderizado, e o SDL o estica para uma janela com o dobro da
largura. Buffers de feedback em resolução reduzida são o que o Milkdrop também faz.
`make bench` remede isso.

### 9. Um laço, três entradas e saídas (`app/`)

Há um único laço de quadros, em `show.c`. O que muda entre os modos é só de onde vêm o
tempo e o áudio de um quadro (`FrameSource`) e para onde vai o quadro pronto (`FrameSink`)
— duas structs de ponteiros de função mais um estado opaco, que é também o que permite
testar o laço contra dublês.

| Modo | Fonte | Destino |
|---|---|---|
| Tocando | Abastece o alto-falante e lê a janela sob o cursor de reprodução | A janela SDL |
| Acompanhando | Pergunta ao mpd onde ele está e esvazia o fifo | A janela SDL |
| Renderizando | Sem relógio nenhum: o quadro *n* está em *n / 30* segundos | Um processo filho ffmpeg alimentado com um PPM por quadro |

Ficar sem música encerra o show e *não* é uma falha; um destino que quebra — um pipe morto
— é. Como uma renderização não tem relógio, ela nunca perde um quadro e dá as mesmas
imagens toda vez.

## O que ainda falta

- **Recorte no plano próximo.** Um triângulo pode passar de qualquer borda do quadro e ser
  cortado nela, mas um com um vértice *atrás da câmera* é descartado inteiro em vez de ser
  cortado no plano.
- **Uma deformação radial.** O `warp` do Milkdrop ondula o feedback conforme a distância ao
  centro. O amostrador anda com o ponto de origem por um valor constante por pixel, que é o
  que o deixa rápido; um termo radial custaria um terço do orçamento do quadro.
- Os **pixel shaders** de warp e composite do Milkdrop não têm equivalente aqui, que é a
  razão honesta pela qual as cenas respondem às categorias em vez de portar arquivos
  `.milk`.

Veja [docs/project-plan.md](docs/project-plan.md) para os requisitos a que isso corresponde.

## Referências

- <https://en.wikipedia.org/wiki/MilkDrop>
- <https://www.geisswerks.com/milkdrop/>
