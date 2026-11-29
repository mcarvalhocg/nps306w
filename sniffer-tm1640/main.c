// Sniffer do barramento TM1640 (driver dos displays) da fonte de bancada NPS306W.
// Escuta DIN/SCLK, remonta a RAM de 16 digitos do TM1640 e decodifica os
// 7 segmentos de volta para numeros -> tensao, corrente e potencia do display.
//
// Somente escuta: os pinos do Pico ficam SEMPRE como entrada, nunca escrevem no
// barramento. Nao mexe na fonte nem no MCU dela.
//
// Ligacao (TM1640B = U6, SOP28; a placa roda em 3,3 V, ligacao direta e segura):
//   TM1640 pino 8  (SCLK) -> GP2  (pino fisico 4 do Pico)
//   TM1640 pino 7  (DIN)  -> GP3  (pino fisico 5 do Pico)
//   TM1640 pino 6  (VSS)  -> GND  (pino fisico 3 do Pico, bem ao lado)
// A ordem GP2/GP3 nao importa: o firmware descobre sozinho qual e o clock.
// (GP0/GP1 ficaram danificados no trabalho de ICP; por isso mudamos de pinos.)

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/clocks.h"
#include "hardware/structs/sio.h"

#define PIN_A 2
#define PIN_B 3

static uint pin_din = PIN_B, pin_clk = PIN_A;
static int  detectado = 0;      // 1 depois que o clock foi identificado
static int  bit_rev = 0;        // 1 = inverte a ordem dos bits de cada byte

#define EVT_MAX  6000
#define EV_START 0x100
#define EV_STOP  0x200
static uint16_t evt[EVT_MAX];
static uint32_t evt_n;

// RAM do TM1640 como o Pico a enxerga (persistente entre capturas)
static uint8_t ram[16];
static uint8_t ram_seen[16];
static uint32_t frames_ok;

static void pins_init(void)
{
    gpio_init(PIN_A); gpio_set_dir(PIN_A, GPIO_IN); gpio_disable_pulls(PIN_A);
    gpio_init(PIN_B); gpio_set_dir(PIN_B, GPIO_IN); gpio_disable_pulls(PIN_B);
}

// ---------------------------------------------------------------- captura
// Laco apertado sobre o registrador de entrada. Trata o caso de DIN e CLK
// mudarem na mesma amostra (o MS51 faz o protocolo por software).
static uint32_t __not_in_flash_func(capture)(uint32_t ms)
{
    const uint32_t mdin = 1u << pin_din, mclk = 1u << pin_clk, mask = mdin | mclk;
    uint32_t n = 0, spin = 0;
    uint32_t bitn = 0, cur = 0;
    int in_frame = 0;
    absolute_time_t until = make_timeout_time_ms(ms);
    uint32_t prev = sio_hw->gpio_in & mask;

    while (n < EVT_MAX) {
        if ((++spin & 0xFFFF) == 0 && time_reached(until)) break;
        uint32_t now = sio_hw->gpio_in & mask;
        if (now == prev) continue;
        uint32_t chg = now ^ prev;

        if (chg & mclk) {
            if (now & mclk) {                        // subida do clock: amostra DIN
                if (in_frame) {
                    if (now & mdin) cur |= 1u << bitn;   // LSB primeiro
                    if (++bitn == 8) { evt[n++] = (uint16_t)cur; cur = 0; bitn = 0; }
                }
            } else if (!in_frame && (prev & mdin) && !(now & mdin)) {
                // START colado na descida do clock (barramento estava ocioso)
                evt[n++] = EV_START; in_frame = 1; bitn = 0; cur = 0;
            }
        } else if (now & mclk) {                     // so DIN mudou, com CLK alto
            if (now & mdin) {                        // subiu -> STOP
                if (in_frame) { evt[n++] = EV_STOP; in_frame = 0; }
            } else {                                 // desceu -> START
                evt[n++] = EV_START; in_frame = 1;
            }
            bitn = 0; cur = 0;
        }
        prev = now;
    }
    evt_n = n;
    return n;
}

// ------------------------------------------------------------- decodificacao
static uint8_t fixbits(uint8_t b)
{
    if (!bit_rev) return b;
    uint8_t r = 0;
    for (int i = 0; i < 8; ++i) if (b & (1u << i)) r |= 0x80u >> i;
    return r;
}

// Aplica os quadros capturados sobre a RAM (que guarda o ultimo estado visto).
static void apply_frames(void)
{
    int addr = 0, fixed = 0;
    uint32_t i = 0;
    while (i < evt_n) {
        if (evt[i] != EV_START) { ++i; continue; }
        ++i;
        int first = 1, nbytes = 0;
        while (i < evt_n && evt[i] != EV_START && evt[i] != EV_STOP) {
            uint8_t b = evt[i] & 0xFF;
            if (first) {
                first = 0;
                if      ((b & 0xC0) == 0x40) fixed = (b & 0x04) ? 1 : 0;  // comando de dados
                else if ((b & 0xC0) == 0xC0) addr  = b & 0x0F;            // endereco
                /* (b & 0xC0) == 0x80 -> controle de brilho, ignora */
            } else {
                ram[addr] = b; ram_seen[addr] = 1; ++nbytes;
                if (!fixed) addr = (addr + 1) & 0x0F;
            }
            ++i;
        }
        if (i < evt_n && evt[i] == EV_STOP) { ++i; if (nbytes) ++frames_ok; }
    }
}

static char seg7(uint8_t b)
{
    switch (fixbits(b) & 0x7F) {
    case 0x3F: return '0';   case 0x06: return '1';
    case 0x5B: return '2';   case 0x4F: return '3';
    case 0x66: return '4';   case 0x6D: return '5';
    case 0x7D: return '6';   case 0x07: return '7';
    case 0x7F: return '8';   case 0x6F: return '9';
    case 0x00: return ' ';   case 0x40: return '-';
    case 0x77: return 'A';   case 0x7C: return 'b';
    case 0x39: return 'C';   case 0x5E: return 'd';
    case 0x79: return 'E';   case 0x71: return 'F';
    case 0x3D: return 'G';   case 0x76: return 'H';
    case 0x38: return 'L';   case 0x54: return 'n';
    case 0x5C: return 'o';   case 0x73: return 'P';
    case 0x50: return 'r';   case 0x78: return 't';
    case 0x3E: return 'U';   case 0x6E: return 'y';
    default:   return '?';
    }
}

// Texto do display: digito + ponto decimal, na ordem dos enderecos
static void display_str(char *out, size_t cap)
{
    size_t k = 0;
    for (int i = 0; i < 16 && k + 3 < cap; ++i) {
        if (!ram_seen[i]) { out[k++] = '_'; continue; }
        out[k++] = seg7(ram[i]);
        if (fixbits(ram[i]) & 0x80) out[k++] = '.';
    }
    out[k] = 0;
}

static void print_ram(void)
{
    printf("RAM:");
    for (int i = 0; i < 16; ++i)
        if (ram_seen[i]) printf(" %02X", ram[i]); else printf(" --");
    printf("\n     ");
    for (int i = 0; i < 16; ++i)
        if (ram_seen[i]) printf("  %c", seg7(ram[i])); else printf("  .");
    printf("\n");
    char s[64];
    display_str(s, sizeof s);
    printf("Display: \"%s\"   (quadros validos ate agora: %lu)\n", s, (unsigned long)frames_ok);
}

// ------------------------------------------------------------------ deteccao
// O clock sempre tem mais transicoes que os dados (2 por bit contra no maximo 1).
static int detect(int verbose)
{
    uint32_t e0 = 0, e1 = 0;
    uint32_t prev = sio_hw->gpio_in;
    absolute_time_t until = make_timeout_time_ms(500);
    while (!time_reached(until)) {
        uint32_t now = sio_hw->gpio_in;
        uint32_t chg = now ^ prev;
        if (chg & (1u << PIN_A)) ++e0;
        if (chg & (1u << PIN_B)) ++e1;
        prev = now;
    }
    if (verbose)
        printf("GP%u: %lu bordas   GP%u: %lu bordas   (em 0,5 s)\n", PIN_A, (unsigned long)e0, PIN_B, (unsigned long)e1);
    if (e0 < 30 && e1 < 30) {
        if (verbose)
            printf("Barramento parado. Confira: TM1640 pino 8 -> GP2, pino 7 -> GP3, pino 6 -> GND, e a fonte ligada.\n");
        return 0;
    }
    if (e0 >= e1) { pin_clk = PIN_A; pin_din = PIN_B; }
    else          { pin_clk = PIN_B; pin_din = PIN_A; }
    detectado = 1;
    if (verbose) printf("Detectado: CLK=GP%u  DIN=GP%u\n", pin_clk, pin_din);
    return 1;
}

static int garante(void)
{
    if (detectado || detect(0)) return 1;
    printf("ERRO: barramento parado. Rode 'ativ' e confira os fios e se a fonte esta ligada.\n");
    return 0;
}

// ------------------------------------------------------------------ comandos
static void cmd_cap(uint32_t ms)
{
    if (!garante()) return;
    uint32_t n = capture(ms);
    printf("eventos: %lu  (CLK=GP%u DIN=GP%u)\n", (unsigned long)n, pin_clk, pin_din);
    uint32_t shown = 0;
    for (uint32_t i = 0; i < n && shown < 400; ++i, ++shown) {
        if      (evt[i] == EV_START) printf("\n[S]");
        else if (evt[i] == EV_STOP)  printf(" [P]");
        else                         printf(" %02X", evt[i] & 0xFF);
    }
    printf("\n");
    apply_frames();
    print_ram();
}

static void cmd_mon(uint32_t secs)
{
    if (!garante()) return;
    printf("Monitorando %lu s (qualquer tecla interrompe)...\n", (unsigned long)secs);
    absolute_time_t fim = make_timeout_time_ms(secs * 1000);
    char ant[64] = "";
    while (!time_reached(fim)) {
        if (getchar_timeout_us(0) != PICO_ERROR_TIMEOUT) break;
        capture(200);
        apply_frames();
        char s[64];
        display_str(s, sizeof s);
        if (strcmp(s, ant)) {
            printf("D %lu", (unsigned long)to_ms_since_boot(get_absolute_time()));
            for (int i = 0; i < 16; ++i) printf(" %02X", ram[i]);
            printf("  \"%s\"\n", s);
            strcpy(ant, s);
        }
    }
}

// Testa a saude de varios pinos sozinhos (SEM nada ligado neles).
static void cmd_diag(void)
{
    static const uint cand[] = { 0, 1, 2, 3, 4, 5, 14, 15, 16, 17, 26, 27 };
    printf("Desligue os fios do lado do Pico antes de rodar este teste.\n");
    printf("Pinos saudaveis (servem para o sniffer):\n");
    for (unsigned i = 0; i < sizeof cand / sizeof cand[0]; ++i) {
        uint p = cand[i];
        gpio_init(p); gpio_set_dir(p, GPIO_IN);
        gpio_pull_up(p);   sleep_ms(3); int up = gpio_get(p);
        gpio_pull_down(p); sleep_ms(3); int dn = gpio_get(p);
        gpio_disable_pulls(p); gpio_set_dir(p, GPIO_IN);
        const char *v = (up && !dn) ? "OK"
                      : (!up && !dn) ? "PRESO EM GND (danificado)"
                      : (up && dn)   ? "PRESO EM 3V3 (danificado)"
                                     : "estranho";
        printf("  GP%-2u: %s\n", p, v);
    }
    pins_init();
}

// Extrai um grupo de 3 digitos (ex.: tensao = enderecos 0..2) como texto "12.3".
static void group_str(int start, char *out)
{
    int k = 0;
    for (int i = start; i < start + 3; ++i) {
        if (!ram_seen[i]) continue;
        char c = seg7(ram[i]);
        if (c != ' ') out[k++] = c;
        if (fixbits(ram[i]) & 0x80) out[k++] = '.';
    }
    if (k == 0) out[k++] = '?';
    out[k] = 0;
}

// Mapa do display da NPS306W (descoberto com o teste do potenciometro):
//   tensao   = enderecos 0..2  (XX.X V)
//   corrente = enderecos 4..6  (X.XX A)
//   potencia = enderecos 8..10 (XX.X W)
//   endereco 12 = indicador (CC/CV), sai como X=hex
static void cmd_log(uint32_t ms)
{
    if (!garante()) return;
    if (ms < 100) ms = 100;
    printf("Logando a cada %lu ms (qualquer tecla para parar)...\n", (unsigned long)ms);
    while (getchar_timeout_us(0) == PICO_ERROR_TIMEOUT) {
        capture(ms < 250 ? ms : 200);
        apply_frames();
        char v[10], i[10], p[10];
        group_str(0, v); group_str(4, i); group_str(8, p);
        printf("L %lu V=%s I=%s P=%s X=%02X\n",
               (unsigned long)to_ms_since_boot(get_absolute_time()), v, i, p, ram[12]);
        sleep_ms(ms);
    }
    printf("log parado\n");
}

static void handle(char *line)
{
    char *cmd = strtok(line, " ");
    char *arg = strtok(NULL, " ");
    if (!cmd) return;
    if      (!strcmp(cmd, "diag"))  cmd_diag();
    else if (!strcmp(cmd, "log"))   cmd_log(arg ? strtoul(arg, NULL, 0) : 1000);
    else if (!strcmp(cmd, "ativ"))  detect(1);
    else if (!strcmp(cmd, "cap"))   cmd_cap(arg ? strtoul(arg, NULL, 0) : 300);
    else if (!strcmp(cmd, "ram"))   { if (garante()) { capture(1000); apply_frames(); print_ram(); } }
    else if (!strcmp(cmd, "mon"))   cmd_mon(arg ? strtoul(arg, NULL, 0) : 30);
    else if (!strcmp(cmd, "limpa")) { memset(ram, 0, sizeof ram); memset(ram_seen, 0, sizeof ram_seen);
                                      frames_ok = 0; printf("RAM zerada\n"); }
    else if (!strcmp(cmd, "rev"))   { bit_rev = arg ? atoi(arg) : !bit_rev;
                                      printf("ordem de bits invertida = %d\n", bit_rev); }
    else if (!strcmp(cmd, "troca")) { uint t = pin_din; pin_din = pin_clk; pin_clk = t; detectado = 1;
                                      printf("CLK=GP%u DIN=GP%u\n", pin_clk, pin_din); }
    else if (!strcmp(cmd, "boot"))  { printf("indo para BOOTSEL\n"); sleep_ms(100); reset_usb_boot(0, 0); }
    else if (!strcmp(cmd, "?")) {
        printf("Sniffer TM1640 - NPS306W (somente escuta)\n"
               "  ativ         mede atividade e descobre qual pino e o clock\n"
               "  cap [ms]     captura e mostra os bytes crus + RAM decodificada\n"
               "  ram          le o display uma vez\n"
               "  mon [s]      acompanha o display e imprime quando muda\n"
               "  log [ms]     imprime V/I/P a cada intervalo (para o CSV no PC)\n"
               "  limpa        zera a RAM guardada\n"
               "  rev [0|1]    inverte a ordem dos bits (se os digitos sairem errados)\n"
               "  troca        troca DIN com CLK\n"
               "Ligacao: TM1640 pino 8 -> GP2, pino 7 -> GP3, pino 6 (GND) -> GND\n");
    } else printf("ERRO: comando desconhecido (? para ajuda)\n");
}

int main(void)
{
    set_sys_clock_khz(200000, true);   // laco de captura mais rapido que o MS51
    stdio_init_all();
    pins_init();
    char line[64];
    int len = 0;
    while (true) {
        int c = getchar_timeout_us(100000);
        if (c == PICO_ERROR_TIMEOUT) continue;
        if (c == '\r' || c == '\n') {
            line[len] = 0;
            if (len) { handle(line); printf("OK\n"); }
            len = 0;
        } else if (len < (int)sizeof line - 1) line[len++] = (char)c;
    }
}
