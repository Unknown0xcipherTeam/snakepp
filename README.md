# Snake++

Jogo da cobrinha para terminal, escrito em C++17 sem nenhuma dependência externa.

Renderização com sequências ANSI, leitura de teclado não bloqueante, velocidade
progressiva e tabuleiro com detecção de vitória.

## Recursos

- Funciona em Windows (console com VT) e Linux/macOS (termios).
- Setas ou WASD para mover.
- Pausa, reinício e saída sem quebrar o terminal.
- Pontuação, velocidade atual e tela de fim de jogo.
- Sem bibliotecas externas — só a standard library.

## Build

```bash
g++ -std=c++17 -O2 -Wall -Wextra snake.cpp -o snake
```

Ou:

```bash
make
./snake
```

Windows com MSVC:

```bat
cl /std:c++17 /O2 /EHsc snake.cpp
snake.exe
```

Windows com MinGW:

```bat
g++ -std=c++17 -O2 snake.cpp -o snake.exe
snake.exe
```

## Controles

| Tecla | Ação |
| --- | --- |
| `W` `A` `S` `D` / setas | mover |
| `P` | pausar / continuar |
| `R` | reiniciar (após fim de jogo) |
| `Q` | sair |

## Estrutura

```
snakepp/
├── snake.cpp   # jogo completo
├── Makefile
└── README.md
```

## Como funciona

O tabuleiro é uma grade de 34 × 16. A cobra é um `std::deque<Point>`: a cabeça
entra na frente e a cauda sai no passo seguinte, o que mantém o custo por frame
constante. O alimento é sorteado entre as células livres. A cada comida a
pontuação sobe e o intervalo entre passos diminui, até o piso de 45 ms.

A leitura de teclado é não bloqueante: no Windows usa `_kbhit`/`_getch`; no
POSIX coloca o terminal em modo raw e usa `select` para checar disponibilidade.
Um guarda RAII restaura o terminal (cursor, modo raw e cores) em qualquer saída.

## Licença

MIT.
