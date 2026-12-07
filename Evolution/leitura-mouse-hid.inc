// ===================================================================
//  ENTRADA — mapa de campos extraído do HID Report Descriptor do mouse
// ===================================================================

struct HidField {
  uint16_t bitOffset;
  uint8_t  bitSize;
  bool     isSigned;
  bool     valid;
};

struct MouseMap {
  bool     locked;        // achamos um relatório com X e Y
  bool     hasReportId;   // o mouse prefixa os relatórios com o Report ID
  uint8_t  reportId;
  HidField x, y, wheel, pan, buttons;
  uint8_t  buttonCount;
};

static void clearField(HidField &f) {
  f.bitOffset = 0;
  f.bitSize   = 0;
  f.isSigned  = false;
  f.valid     = false;
}

static void clearMap(MouseMap &m) {
  m.locked      = false;
  m.hasReportId = false;
  m.reportId    = 0;
  m.buttonCount = 0;
  clearField(m.x);
  clearField(m.y);
  clearField(m.wheel);
  clearField(m.pan);
  clearField(m.buttons);
}

// Lê um campo de tamanho arbitrário (8, 12, 16 bits…) em qualquer offset de
// bit e aplica extensão de sinal pelo tamanho REAL declarado pelo mouse.
// É isso que faz mouse de 8 bits e de 16 bits funcionarem sem caso especial.
static int32_t extractField(const uint8_t *buf, uint8_t len, const HidField &f) {
  if (!f.valid || f.bitSize == 0 || f.bitSize > 32) return 0;

  uint16_t endBit = f.bitOffset + f.bitSize;
  if (((uint16_t)(endBit + 7) >> 3) > len) return 0;   // relatório curto demais

  uint32_t v = 0;
  for (uint8_t i = 0; i < f.bitSize; i++) {
    uint16_t b = f.bitOffset + i;
    if (buf[b >> 3] & (uint8_t)(1 << (b & 7))) v |= (1UL << i);
  }

  if (f.isSigned && f.bitSize < 32 && (v & (1UL << (f.bitSize - 1)))) {
    v |= (0xFFFFFFFFUL << f.bitSize);   // extensão de sinal
  }
  return (int32_t)v;
}

// ===================================================================
//  Parser do HID Report Descriptor
//
//  Recebe o descriptor em pedaços de 64 bytes, então é uma máquina de
//  estados byte a byte: um item HID pode cruzar a fronteira de dois
//  pedaços e não dá pra olhar pra frente.
// ===================================================================

#define EVO_MAX_USAGES 8

class RptDescParser : public USBReadParser {
  // montagem do item corrente
  uint8_t  prefix;
  uint8_t  dataLen;
  uint8_t  dataGot;
  uint32_t data;
  uint8_t  state;        // 0 = esperando prefixo, 1 = juntando dados, 2 = long item

  uint8_t  longSkip;

  // estado global do descriptor
  uint16_t usagePage;
  uint8_t  reportSize;
  uint8_t  reportCount;
  int32_t  logicalMin;
  uint16_t bitPos;       // posição de bit dentro do relatório corrente

  // estado local (zerado a cada item Main)
  uint32_t usages[EVO_MAX_USAGES];
  uint8_t  usageCount;
  uint32_t usageMin;
  bool     hasUsageRange;

  // relatório em construção
  uint8_t  curReportId;
  bool     sawReportId;
  HidField wX, wY, wWheel, wPan, wButtons;
  uint8_t  wButtonCount;

  MouseMap result;

  void clearLocals() {
    usageCount    = 0;
    usageMin      = 0;
    hasUsageRange = false;
  }

  void clearWorking() {
    clearField(wX);
    clearField(wY);
    clearField(wWheel);
    clearField(wPan);
    clearField(wButtons);
    wButtonCount = 0;
    bitPos       = 0;
  }

  // Se o relatório em construção tem X e Y, ele é o mouse. O primeiro que
  // aparecer vence — os demais Report IDs (teclado, consumer) são ignorados.
  void commitIfMouse() {
    if (result.locked) return;
    if (!wX.valid || !wY.valid) return;

    result.locked      = true;
    result.hasReportId = sawReportId;
    result.reportId    = curReportId;
    result.x           = wX;
    result.y           = wY;
    result.wheel       = wWheel;
    result.pan         = wPan;
    result.buttons     = wButtons;
    result.buttonCount = wButtonCount;
  }

  void setField(HidField &f, uint16_t offset) {
    if (f.valid) return;              // primeira ocorrência vence
    f.bitOffset = offset;
    f.bitSize   = reportSize;
    f.isSigned  = (logicalMin < 0);
    f.valid     = true;
  }

  void handleInput(uint32_t flags) {
    bool isConstant = (flags & 0x01) != 0;
    bool isVariable = (flags & 0x02) != 0;

    // Constante é padding e Array não é usado por mouse — só avança os bits.
    if (!isConstant && isVariable) {
      for (uint8_t i = 0; i < reportCount; i++) {
        uint32_t u;
        if (hasUsageRange) {
          u = usageMin + i;
        } else if (i < usageCount) {
          u = usages[i];
        } else if (usageCount > 0) {
          u = usages[usageCount - 1];   // último usage se repete
        } else {
          continue;
        }

        // Usage de 4 bytes carrega a página no word alto.
        uint16_t page = (uint16_t)(u >> 16);
        if (page == 0) page = usagePage;
        uint16_t usg = (uint16_t)(u & 0xFFFF);

        uint16_t offset = bitPos + (uint16_t)i * reportSize;

        if (page == 0x01) {              // Generic Desktop
          if (usg == 0x30)      setField(wX, offset);
          else if (usg == 0x31) setField(wY, offset);
          else if (usg == 0x38) setField(wWheel, offset);
        } else if (page == 0x09) {       // Button
          if (usg >= 1 && usg <= 8) {
            if (!wButtons.valid) {
              // Recua até o offset do botão 1 — os demais vêm em sequência.
              // O guard evita underflow do uint16_t num descriptor que declare
              // um botão N sem os anteriores.
              uint16_t back = (uint16_t)(usg - 1) * reportSize;
              wButtons.bitOffset = (offset >= back) ? (uint16_t)(offset - back) : offset;
              wButtons.bitSize   = reportSize;
              wButtons.isSigned  = false;
              wButtons.valid     = true;
            }
            if (usg > wButtonCount) wButtonCount = usg;
          }
        } else if (page == 0x0C && usg == 0x0238) {   // Consumer / AC Pan
          setField(wPan, offset);
        }
      }
    }

    bitPos += (uint16_t)reportSize * reportCount;
  }

  int32_t signedData() const {
    // Logical Minimum vem com o tamanho do item; estende o sinal.
    if (dataLen == 1) return (int32_t)(int8_t)(data & 0xFF);
    if (dataLen == 2) return (int32_t)(int16_t)(data & 0xFFFF);
    return (int32_t)data;
  }

  void handleItem() {
    uint8_t tag = prefix & 0xFC;   // tag + type, sem os bits de tamanho

    switch (tag) {
      // ---------- Global ----------
      case 0x04: usagePage   = (uint16_t)data; break;   // Usage Page
      case 0x14: logicalMin  = signedData();   break;   // Logical Minimum
      case 0x74: reportSize  = (uint8_t)data;  break;   // Report Size
      case 0x94: reportCount = (uint8_t)data;  break;   // Report Count

      case 0x84:                                        // Report ID
        commitIfMouse();        // fecha o relatório anterior antes de trocar
        sawReportId = true;
        curReportId = (uint8_t)data;
        clearWorking();         // cada Report ID tem seu próprio stream de bits
        break;

      // ---------- Local ----------
      case 0x08:                                        // Usage
        if (usageCount < EVO_MAX_USAGES) usages[usageCount++] = data;
        break;
      case 0x18:                                        // Usage Minimum
        usageMin = data;
        hasUsageRange = true;
        break;
      case 0x28:                                        // Usage Maximum
        hasUsageRange = true;
        break;

      // ---------- Main ----------
      case 0x80: handleInput(data); clearLocals(); break;   // Input
      case 0x90:                                            // Output
      case 0xB0:                                            // Feature
      case 0xA0:                                            // Collection
      case 0xC0: clearLocals(); break;                      // End Collection

      default: break;   // Push/Pop e o resto não afetam layout de mouse
    }
  }

  void feedByte(uint8_t b) {
    if (state == 2) {                 // pulando um long item
      if (longSkip > 0) longSkip--;
      if (longSkip == 0) state = 0;
      return;
    }

    if (state == 1) {
      data |= ((uint32_t)b) << (8 * dataGot);
      dataGot++;
      if (dataGot >= dataLen) {
        state = 0;
        handleItem();
      }
      return;
    }

    // state == 0: byte de prefixo
    if (b == 0xFE) {                  // long item (raríssimo em mouse)
      state = 2;
      longSkip = 2;                   // bDataSize + bLongItemTag; dados ignorados
      return;
    }

    prefix  = b;
    dataLen = b & 0x03;
    if (dataLen == 3) dataLen = 4;
    data    = 0;
    dataGot = 0;

    if (dataLen == 0) handleItem();
    else state = 1;
  }

public:
  RptDescParser() { reset(); }

  void reset() {
    state = 0; prefix = 0; dataLen = 0; dataGot = 0; data = 0; longSkip = 0;
    usagePage = 0; reportSize = 0; reportCount = 0; logicalMin = 0;
    curReportId = 0; sawReportId = false;
    clearLocals();
    clearWorking();
    clearMap(result);
  }

  // Chamado depois que o descriptor inteiro chegou: fecha o último relatório.
  void finish() { commitIfMouse(); }

  const MouseMap &map() const { return result; }
  bool found() const { return result.locked; }

  void Parse(const uint16_t len, const uint8_t *pbuf, const uint16_t &offset
             __attribute__((unused))) override {
    for (uint16_t i = 0; i < len; i++) feedByte(pbuf[i]);
  }
};
