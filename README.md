# NPS306W — captura do display (tensão, corrente, potência)

Captura ao vivo os valores mostrados nos displays de uma fonte de bancada **NPS306W**,
escutando o barramento do driver de display **TM1640B** com um **Raspberry Pi Pico**.

O firmware do microcontrolador da fonte (**Nuvoton MS51FB9AE**) está travado (bit LOCK),
então não dá para copiar o firmware. Em vez disso, o Pico **escuta** o barramento de 2 fios
(DIN/SCLK) entre o MS51 e o TM1640, remonta a RAM dos dígitos e decodifica os 7 segmentos
de volta para números. Só escuta — não escreve no barramento nem interfere na fonte.

## Mapa do display (TM1640, 16 dígitos)

| Grandeza | Endereços | Formato |
|---|---|---|
| Tensão   | 0–2  | XX.X V |
| Corrente | 4–6  | X.XX A |
| Potência | 8–10 | XX.X W (= V × I) |
| Indicador (CC/CV?) | 12 | 1 segmento |

## Ligação

| TM1640B (U6, SOP28) | Raspberry Pi Pico |
|---|---|
| pino 8 — SCLK | GP2 (pino físico 4) |
| pino 7 — DIN  | GP3 (pino físico 5) |
| pino 6 — VSS  | GND (pino físico 3) |

A ordem SCLK/DIN pode ser trocada: o firmware descobre sozinho qual é o clock.
A fonte roda em 3,3 V, então a ligação é direta.

> Observação: os pinos **GP0 e GP1** do Pico usado neste projeto ficaram danificados
> (presos no GND) num trabalho anterior de ICP; por isso a escuta usa GP2/GP3. O comando
> `diag` mostra a saúde de cada pino.

## Pastas

- [`sniffer-tm1640/`](sniffer-tm1640) — firmware do Pico (pico-sdk). Compile com `build.sh`
  (ferramentas em `~/tools/pico`); gera `uf2/sniffer-tm1640.uf2`.
- [`painel/painel-nps306w.html`](painel/painel-nps306w.html) — painel ao vivo. **Arquivo local**:
  abra no **Chrome ou Edge**, clique em Conectar, escolha a porta (aparece como **NPS306W**).
  Mostra medidores de V/I/P com sparklines e grava **CSV**. Um artifact publicado não acessa
  a porta serial, por isso o painel é um arquivo local que usa a Web Serial API.

## Comandos do firmware (porta serial, 115200)

| Comando | O que faz |
|---|---|
| `ativ` | mede atividade e descobre qual pino é o clock |
| `cap [ms]` | captura os bytes crus + RAM decodificada |
| `ram` | lê o display uma vez |
| `mon [s]` | acompanha o display e imprime quando muda |
| `log [ms]` | imprime `L <ms> V=.. I=.. P=.. X=..` (consumido pelo painel) |
| `diag` | testa a saúde dos pinos GP0–GP27 |
| `boot` | entra em BOOTSEL para regravar |

## Notas

- **Corrente fantasma (~0,09 A):** ligar o GND do Pico (terra lógico da placa, comum com o
  negativo da saída) ao terra do PC pelo USB cria um laço de terra que o amperímetro da fonte
  lê. Inofensivo para a leitura; para medida limpa, alimente o Pico por fonte isolada
  (notebook na bateria, power bank ou isolador USB).
- O nome **"NPS306W"** foi gravado no descritor USB do Pico (aparece no seletor de porta do
  Chrome e nos detalhes do dispositivo no Windows).

## Licença

Uso pessoal. O protocolo ICP de referência (não usado no produto final) vem do projeto
`nikitalita/NuMicro-8051-prog` (MIT).
