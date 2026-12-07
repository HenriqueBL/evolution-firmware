/*
  evo_siphash.h — SipHash-2-4 (Aumasson & Bernstein) para AVR e para o host

  MAC com chave que autentica o Feature Report de comando (§1 do plano em
  melhorias_arduino.md). O MESMO arquivo compila no firmware (avr-gcc) e no
  host C++ (MSVC) — de proposito: se as duas pontas nao calcularem bit a bit
  o mesmo MAC, a placa rejeita TODO comando e o bot para. Um unico arquivo
  elimina a classe inteira de bug "as duas implementacoes divergiram".

  ==================================================================
  POR QUE SipHash E NAO HMAC-SHA256

  A primeira versao desta camada usava HMAC-SHA256. Foi MEDIDO no toolchain
  do proprio Arduino (avr-gcc 7.3.0, -Os, atmega32u4) e nao cabe:

                        HMAC-SHA256      SipHash-2-4 (este)
      flash               4380 B            2100 B
      stack de pico        716 B              ~90 B
      ciclos            ~94.000             4.605
      tempo @16MHz        ~5,9 ms           0,288 ms

  Os 5,9 ms sao fatais, e nao por causa da vazao: o loop() fica bloqueado
  esse tempo todo, entao Usb.Task() NAO roda e o mouse fisico para de ser
  lido. E exatamente o engasgo que a FW 1.4 tinha e a 1.6 consertou (ver o
  historico no cabecalho do passthrough_hid.ino). Reintroduzir isso em nome
  de "seguranca" seria trocar um problema real por outro pior.

  SipHash-2-4 e feito para este caso: MAC com chave, mensagem CURTA (aqui
  sao 5 bytes), hardware limitado.

  ==================================================================
  ESCOPO REAL DESTA PROTECAO — nao se iluda

  A chave vive no flash da placa E no binario do host. O proprio plano
  reconhece (§13/§17) que avrdude le o flash de um 32u4 sem protecao, e no
  host ela esta dentro do .exe. Entao isto NAO protege contra quem faz
  engenharia reversa: protege contra injecao OPORTUNISTA — outro processo
  no PC que simplesmente abra o mesmo HID device e mande um SET_REPORT
  bem-formado, que era o que funcionava antes desta camada existir.

  Vale a pena porque agora custa 0,288 ms. Nao valeria a 5,9 ms.

  ==================================================================
  VALIDACAO

  Os 9 vetores oficiais de SipHash-2-4 (chave 000102..0f, mensagem 00,01,..)
  foram conferidos com este codigo compilado e EXECUTADO no host, contra uma
  segunda implementacao independente escrita direto da spec com uint64_t.
  Os tres concordam. Ver tests/test_siphash.c.
  ==================================================================
*/
#ifndef EVO_SIPHASH_H
#define EVO_SIPHASH_H

#include <stdint.h>

#define EVO_SIPHASH_KEY_SIZE 16   /* SipHash usa chave de 128 bits */

/* Par (hi,lo) de 32 bits em vez de uint64_t: no AVR de 8 bits o uint64_t cai
   nos helpers genericos do libgcc (__rotldi3, __adddi3), que tem loop interno
   e dominavam o custo. Medido: 7028 B de flash com uint64_t inlinado contra
   2100 B assim. */
typedef struct { uint32_t hi, lo; } evo_u64;

#define EVO_ADD64(a, b) do {                                  \
    uint32_t _t = (a).lo + (b).lo;                            \
    (a).hi = (a).hi + (b).hi + (_t < (a).lo ? 1u : 0u);       \
    (a).lo = _t;                                              \
  } while (0)

#define EVO_XOR64(a, b) do { (a).hi ^= (b).hi; (a).lo ^= (b).lo; } while (0)

/* rotacao a esquerda por n, com 0 < n < 32 */
#define EVO_ROTL64(a, n) do {                                 \
    uint32_t _h = (a).hi, _l = (a).lo;                        \
    (a).hi = (_h << (n)) | (_l >> (32 - (n)));                \
    (a).lo = (_l << (n)) | (_h >> (32 - (n)));                \
  } while (0)

/* rotacao por 32 e so trocar as metades — sai de graca */
#define EVO_SWAP64(a) do { uint32_t _t = (a).hi; (a).hi = (a).lo; (a).lo = _t; } while (0)

#if defined(__GNUC__)
#  define EVO_NOINLINE __attribute__((noinline))
#else
#  define EVO_NOINLINE
#endif

static uint32_t evo_ld32le(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Uma ronda SipHash sobre o estado v[0..3].
   noinline DE PROPOSITO: com as 6 rondas inlinadas o corpo explodia o flash
   (medido: 7028 B contra 2100 B assim), e sobra pouco espaco no 32u4 — o
   firmware sozinho ja ocupa 19196 dos 28672 bytes utilizaveis. O custo do
   call e ~50 ciclos no total, irrelevante perto do orcamento de 1 ms. */
EVO_NOINLINE
static void evo_sipround(evo_u64 *v) {
  evo_u64 v0 = v[0], v1 = v[1], v2 = v[2], v3 = v[3];
  EVO_ADD64(v0, v1); EVO_ROTL64(v1, 13); EVO_XOR64(v1, v0); EVO_SWAP64(v0);
  EVO_ADD64(v2, v3); EVO_ROTL64(v3, 16); EVO_XOR64(v3, v2);
  EVO_ADD64(v0, v3); EVO_ROTL64(v3, 21); EVO_XOR64(v3, v0);
  EVO_ADD64(v2, v1); EVO_ROTL64(v1, 17); EVO_XOR64(v1, v2); EVO_SWAP64(v2);
  v[0] = v0; v[1] = v1; v[2] = v2; v[3] = v3;
}

/* SipHash-2-4: 2 rondas por bloco de mensagem, 4 na finalizacao.
   `key` tem EVO_SIPHASH_KEY_SIZE bytes. Devolve o MAC de 64 bits. */
static evo_u64 evo_siphash24(const uint8_t *key, const uint8_t *in, uint8_t inlen) {
  evo_u64 k0 = { evo_ld32le(key + 4),  evo_ld32le(key) };
  evo_u64 k1 = { evo_ld32le(key + 12), evo_ld32le(key + 8) };
  evo_u64 v[4] = {
    { k0.hi ^ 0x736f6d65u, k0.lo ^ 0x70736575u },
    { k1.hi ^ 0x646f7261u, k1.lo ^ 0x6e646f6du },
    { k0.hi ^ 0x6c796765u, k0.lo ^ 0x6e657261u },
    { k1.hi ^ 0x74656462u, k1.lo ^ 0x79746573u }
  };

  const uint8_t left = inlen & 7;
  const uint8_t *end = in + inlen - left;

  for (; in != end; in += 8) {
    evo_u64 m = { evo_ld32le(in + 4), evo_ld32le(in) };
    EVO_XOR64(v[3], m);
    evo_sipround(v); evo_sipround(v);
    EVO_XOR64(v[0], m);
  }

  /* bloco final: bytes restantes + o comprimento no byte mais alto */
  {
    evo_u64 b; b.hi = (uint32_t)inlen << 24; b.lo = 0;
    switch (left) {
      case 7: b.hi |= (uint32_t)in[6] << 16; /* fallthrough */
      case 6: b.hi |= (uint32_t)in[5] << 8;  /* fallthrough */
      case 5: b.hi |= (uint32_t)in[4];       /* fallthrough */
      case 4: b.lo |= (uint32_t)in[3] << 24; /* fallthrough */
      case 3: b.lo |= (uint32_t)in[2] << 16; /* fallthrough */
      case 2: b.lo |= (uint32_t)in[1] << 8;  /* fallthrough */
      case 1: b.lo |= (uint32_t)in[0];       break;
      case 0: break;
    }

    EVO_XOR64(v[3], b);
    evo_sipround(v); evo_sipround(v);
    EVO_XOR64(v[0], b);
  }

  v[2].lo ^= 0xffu;
  evo_sipround(v); evo_sipround(v); evo_sipround(v); evo_sipround(v);

  {
    evo_u64 r = { v[0].hi ^ v[1].hi ^ v[2].hi ^ v[3].hi,
                  v[0].lo ^ v[1].lo ^ v[2].lo ^ v[3].lo };
    return r;
  }
}

#endif /* EVO_SIPHASH_H */
