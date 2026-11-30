// ESP32-C3 + MPR121 x 3 터치 테스트
//
// 터치 번호: #1 = 1~12, #2 = 13~24, #3 = 25~36 (각 보드의 ELE0~ELE11 순서)
//
// 보드: ESP32C3 Dev Module
// 내장 USB로 연결하면 Tools > USB CDC On Boot > Enabled
// 시리얼 모니터: 115200 baud
// 외부 라이브러리 필요 없음

#include <Wire.h>

// 선택한 보드의 기본 I2C 핀 (ESP32C3 Dev Module: SDA = GPIO8, SCL = GPIO9)
// 실제 배선이 다르면 이 두 줄만 숫자로 바꾼다.
constexpr int PIN_SDA = SDA;
constexpr int PIN_SCL = SCL;

constexpr uint32_t I2C_CLOCK_HZ = 100000;
constexpr uint32_t POLL_INTERVAL_MS = 10;
constexpr uint32_t RETRY_INTERVAL_MS = 3000;

// 감도: 값이 작을수록 민감하다. RELEASE는 TOUCH보다 작아야 한다.
constexpr uint8_t TOUCH_THRESHOLD = 12;
constexpr uint8_t RELEASE_THRESHOLD = 6;

constexpr uint8_t ELECTRODE_COUNT = 12;

// MPR121 레지스터
constexpr uint8_t REG_TOUCH_STATUS = 0x00;
constexpr uint8_t REG_TOUCH_THRESHOLD = 0x41;  // ELE0 터치, 0x42 = ELE0 릴리즈, ...
constexpr uint8_t REG_CDT_CONFIG = 0x5D;
constexpr uint8_t REG_ECR = 0x5E;
constexpr uint8_t REG_SOFT_RESET = 0x80;

constexpr uint8_t CDT_CONFIG_DEFAULT = 0x24;  // 리셋 직후 값 (칩 확인용)
constexpr uint8_t ECR_RUN = 0x8F;             // 기준값 자동 설정, ELE0~ELE11 사용
constexpr uint16_t STATUS_OVCF = 0x8000;      // 과전류 플래그

struct RegValue {
  uint8_t reg;
  uint8_t value;
};

constexpr RegValue INIT_REGS[] = {
  // 기준값 추적 필터
  { 0x2B, 0x01 }, { 0x2C, 0x01 }, { 0x2D, 0x0E }, { 0x2E, 0x00 },  // 상승
  { 0x2F, 0x01 }, { 0x30, 0x05 }, { 0x31, 0x01 }, { 0x32, 0x00 },  // 하강
  { 0x33, 0x00 }, { 0x34, 0x00 }, { 0x35, 0x00 },                  // 터치 중
  { 0x5B, 0x11 },            // 터치/릴리즈 디바운스 1
  { 0x5C, 0x10 },            // 충전 전류 16uA
  { REG_CDT_CONFIG, 0x20 },  // 충전 시간 0.5us, 샘플 주기 1ms
  // 전극별 충전값 자동 설정 (VDD 3.3V 기준)
  { 0x7B, 0x0B },
  { 0x7D, 200 },  // USL
  { 0x7E, 130 },  // LSL
  { 0x7F, 180 },  // TL
};

struct Board {
  const char *name;
  uint8_t addr;
  uint8_t firstNumber;
  bool ready;
  uint16_t touched;
};

// 주소는 개발로그.md의 표와 동일
Board boards[] = {
  { "#1", 0x5A, 1, false, 0 },
  { "#2", 0x5B, 13, false, 0 },
  { "#3", 0x5C, 25, false, 0 },
};

uint32_t lastRetryMs = 0;

bool writeReg(uint8_t addr, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t length) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  if (Wire.requestFrom(addr, length) != length) {
    return false;
  }
  for (uint8_t i = 0; i < length; i++) {
    data[i] = Wire.read();
  }
  return true;
}

bool initBoard(Board &board) {
  board.touched = 0;

  if (!writeReg(board.addr, REG_SOFT_RESET, 0x63)) {
    return false;
  }
  delay(1);

  uint8_t config = 0;
  if (!readRegs(board.addr, REG_CDT_CONFIG, &config, 1) || config != CDT_CONFIG_DEFAULT) {
    return false;
  }

  for (uint8_t i = 0; i < ELECTRODE_COUNT; i++) {
    if (!writeReg(board.addr, REG_TOUCH_THRESHOLD + i * 2, TOUCH_THRESHOLD)
        || !writeReg(board.addr, REG_TOUCH_THRESHOLD + i * 2 + 1, RELEASE_THRESHOLD)) {
      return false;
    }
  }

  for (const RegValue &item : INIT_REGS) {
    if (!writeReg(board.addr, item.reg, item.value)) {
      return false;
    }
  }

  // 설정을 모두 쓴 뒤 마지막에 측정을 시작한다.
  return writeReg(board.addr, REG_ECR, ECR_RUN);
}

void connectBoard(Board &board) {
  board.ready = initBoard(board);
  Serial.printf("MPR121 %s (0x%02X): %s\n", board.name, board.addr,
                board.ready ? "OK" : "없음");
}

void pollBoard(Board &board) {
  uint8_t data[2];
  if (!readRegs(board.addr, REG_TOUCH_STATUS, data, sizeof(data))) {
    board.ready = false;
    Serial.printf("MPR121 %s: 통신 끊김\n", board.name);
    return;
  }

  const uint16_t status = data[0] | (data[1] << 8);
  if (status & STATUS_OVCF) {
    board.ready = false;
    Serial.printf("MPR121 %s: 과전류 감지, REXT 배선 확인\n", board.name);
    return;
  }

  const uint16_t newlyTouched = status & ~board.touched;
  for (uint8_t i = 0; i < ELECTRODE_COUNT; i++) {
    if (newlyTouched & (1 << i)) {
      Serial.printf("터치: %d (%s ELE%d)\n", board.firstNumber + i, board.name, i);
    }
  }
  board.touched = status;
}

void setup() {
  Serial.begin(115200);
  delay(2000);  // USB 시리얼 연결 대기

  Serial.printf("SDA = GPIO%d, SCL = GPIO%d\n", PIN_SDA, PIN_SCL);

  if (!Wire.begin(PIN_SDA, PIN_SCL, I2C_CLOCK_HZ)) {
    Serial.println("I2C 초기화 실패: 핀 번호 확인");
    while (true) {
      delay(1000);
    }
  }

  Serial.println("전극에서 손을 떼세요.");
  for (Board &board : boards) {
    connectBoard(board);
  }
  lastRetryMs = millis();
}

void loop() {
  for (Board &board : boards) {
    if (board.ready) {
      pollBoard(board);
    }
  }

  // 연결되지 않은 보드만 주기적으로 다시 시도한다.
  if (millis() - lastRetryMs >= RETRY_INTERVAL_MS) {
    lastRetryMs = millis();
    for (Board &board : boards) {
      if (!board.ready) {
        connectBoard(board);
      }
    }
  }

  delay(POLL_INTERVAL_MS);
}
