// ESP32-C3 I2C 스캐너 (MPR121 테스트보드 확인용)
//
// 보드: ESP32C3 Dev Module
// 내장 USB로 연결하면 Tools > USB CDC On Boot > Enabled
// 시리얼 모니터: 115200 baud

#include <Wire.h>

// 선택한 보드의 기본 I2C 핀 (ESP32C3 Dev Module: SDA = GPIO8, SCL = GPIO9)
// 실제 배선이 다르면 이 두 줄만 숫자로 바꾼다.
constexpr int PIN_SDA = SDA;
constexpr int PIN_SCL = SCL;

constexpr uint32_t I2C_CLOCK_HZ = 100000;
constexpr uint32_t SCAN_INTERVAL_MS = 3000;

constexpr uint8_t ADDR_FIRST = 0x08;
constexpr uint8_t ADDR_LAST = 0x77;

// endTransmission() 반환값
constexpr uint8_t I2C_OK = 0;
constexpr uint8_t I2C_ADDR_NACK = 2;  // 해당 주소에 장치 없음 (정상)

struct Board {
  const char *name;
  uint8_t addr;
};

// 개발로그.md의 주소 표와 동일
constexpr Board BOARDS[] = {
  { "MPR121 #1", 0x5A },
  { "MPR121 #2", 0x5B },
  { "MPR121 #3", 0x5C },
};

uint8_t probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission();
}

void scan() {
  bool found[128] = {};
  int foundCount = 0;
  int errorCount = 0;

  Serial.println("---- I2C 스캔 ----");

  for (uint8_t addr = ADDR_FIRST; addr <= ADDR_LAST; addr++) {
    const uint8_t result = probe(addr);
    if (result == I2C_OK) {
      found[addr] = true;
      foundCount++;
      Serial.printf("발견: 0x%02X\n", addr);
    } else if (result != I2C_ADDR_NACK) {
      errorCount++;
    }
  }

  for (const Board &board : BOARDS) {
    Serial.printf("%s (0x%02X): %s\n", board.name, board.addr,
                  found[board.addr] ? "OK" : "없음");
  }

  Serial.printf("총 %d개 발견\n", foundCount);
  if (errorCount > 0) {
    Serial.printf("버스 오류 %d회: SDA/SCL 배선과 풀업 확인\n", errorCount);
  }
  Serial.println();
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
}

void loop() {
  scan();
  delay(SCAN_INTERVAL_MS);
}
