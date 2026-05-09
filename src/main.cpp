/*
 * Кормушка для рыб — Arduino Nano + ULN2003 + 28-BYJ48 (энергоэффективный режим)
 *
 * В простое: Power Down sleep, пробуждение по WDT раз в 8 с → средний ток порядка
 * десятков мкА (пики ~15 мА только при пробуждении и при работе мотора).
 * Отключены ADC, TWI, UART; неиспользуемые пины — выход LOW; мотор без питания между подачами.
 *
 * ПОДКЛЮЧЕНИЕ:
 *   ULN2003: IN1->D7, IN2->D6, IN3->D5, IN4->D4; питание 5V и GND от Nano.
 *   Мотор 28-BYJ48: к выходам ULN2003 (OUT1–OUT4).
 *
 * НАСТРОЙКИ (в начале файла):
 *   FEED_INTERVAL_MINUTES — интервал между подачами в минутах (например 30, 720 = 12 ч).
 *   STEPS_PER_FEED — шагов на порцию.
 *   При включении — одна ручная (тестовая) подача (можно отключить в setup).
 */

#include <Arduino.h>
#include <avr/power.h>
#include <avr/wdt.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>

// ============== НАСТРОЙКИ ==============
// Интервал между подачами (в минутах)
const uint16_t FEED_INTERVAL_MINUTES = 1440;  // например 720 = 12 часов
// Тиков WDT до подачи (1 тик = 8 с)
const uint32_t FEED_INTERVAL_WAKES = (uint32_t)FEED_INTERVAL_MINUTES * 60u / 8u;

// Шагов на одну порцию (28-BYJ48: 4096 полных шагов = 1 оборот; 512 ≈ 1/8 оборота)
const uint16_t STEPS_PER_FEED = 2500;

// Задержка между шагами (мс)
const uint8_t STEP_DELAY_MS = 2;
// =======================================

// Пины шаговика (ULN2003 IN1–IN4)
const uint8_t PIN_IN1 = 7;
const uint8_t PIN_IN2 = 6;
const uint8_t PIN_IN3 = 5;
const uint8_t PIN_IN4 = 4;

// Полушаговая последовательность для 28-BYJ48 (4 фазы)
const uint8_t STEP_SEQ[8][4] = {
    {1, 0, 0, 0},
    {1, 1, 0, 0},
    {0, 1, 0, 0},
    {0, 1, 1, 0},
    {0, 0, 1, 0},
    {0, 0, 1, 1},
    {0, 0, 0, 1},
    {1, 0, 0, 1},
};

volatile bool wdt_wake = false;
volatile uint32_t wdt_count = 0;
bool feed_requested = false;

static void setupWdt() {
  cli();
  wdt_reset();
  WDTCSR = (1 << WDCE) | (1 << WDE);
  WDTCSR = (1 << WDIE) | (1 << WDP3) | (1 << WDP0);  // 8 с, только прерывание
  sei();
}

void setupMotorPins() {
  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  pinMode(PIN_IN3, OUTPUT);
  pinMode(PIN_IN4, OUTPUT);
  digitalWrite(PIN_IN1, LOW);
  digitalWrite(PIN_IN2, LOW);
  digitalWrite(PIN_IN3, LOW);
  digitalWrite(PIN_IN4, LOW);
}

// Неиспользуемые пины — в выход с LOW, чтобы не тянуть ток на плавающих входах
void disableUnusedPins() {
  const uint8_t unused[] = {0, 1, 2, 3, 8, 9, 10, 11, 12, 13};
  for (uint8_t i = 0; i < sizeof(unused) / sizeof(unused[0]); i++) {
    pinMode(unused[i], OUTPUT);
    digitalWrite(unused[i], LOW);
  }
}

void motorOff() {
  digitalWrite(PIN_IN1, LOW);
  digitalWrite(PIN_IN2, LOW);
  digitalWrite(PIN_IN3, LOW);
  digitalWrite(PIN_IN4, LOW);
}

void doOneStep(uint8_t phase) {
  digitalWrite(PIN_IN1, STEP_SEQ[phase][0]);
  digitalWrite(PIN_IN2, STEP_SEQ[phase][1]);
  digitalWrite(PIN_IN3, STEP_SEQ[phase][2]);
  digitalWrite(PIN_IN4, STEP_SEQ[phase][3]);
  delay(STEP_DELAY_MS);
}

void doFeed() {
  for (uint16_t i = 0; i < STEPS_PER_FEED; i++) {
    doOneStep(i & 7);
  }
  motorOff();
}

void setup() {
  setupMotorPins();
  motorOff();
  disableUnusedPins();
  setupWdt();

  power_adc_disable();
  power_twi_disable();
  power_usart0_disable();

  // Одна ручная подача при включении (закомментируйте, если не нужна)
  doFeed();
  delay(500);
}

void loop() {
  if (wdt_wake) {
    wdt_wake = false;
    wdt_reset();
    wdt_count++;
    if (wdt_count >= FEED_INTERVAL_WAKES) {
      wdt_count = 0;
      feed_requested = true;
    }
  }

  if (feed_requested) {
    feed_requested = false;
    doFeed();
  }

  // Сон до следующего тика WDT (~5–15 мкА в Power Down)
  while (!wdt_wake) {
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    sleep_enable();
    sei();
    sleep_cpu();
    sleep_disable();
  }
}

ISR(WDT_vect) {
  wdt_wake = true;
}
