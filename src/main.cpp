#include <Arduino.h>
#include <SoftwareSerial.h>
#include <Protocol.h>

const uint8_t MODEM_RX_PIN = 3;
const uint8_t MODEM_TX_PIN = 2;

const uint32_t BAUD = 9600;

SoftwareSerial modemSerial(MODEM_RX_PIN, MODEM_TX_PIN);
Protocol bridge(Serial, modemSerial);

void setup() {
  Serial.begin(BAUD);
  modemSerial.begin(BAUD);
  bridge.begin();
}

void loop() {
  bridge.poll();
}
