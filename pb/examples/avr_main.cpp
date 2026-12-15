#if defined(__AVR__)

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#include "pb/avr_bus.hpp"
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

namespace {

void uartInit(uint32_t baud) {
    const uint16_t ubrr = static_cast<uint16_t>((F_CPU / (16UL * baud)) - 1UL);
    UBRR0H = static_cast<uint8_t>(ubrr >> 8U);
    UBRR0L = static_cast<uint8_t>(ubrr & 0xFFU);
    UCSR0B = static_cast<uint8_t>(1U << TXEN0);
    UCSR0C = static_cast<uint8_t>((1U << UCSZ01) | (1U << UCSZ00));
}

void uartPutChar(char c) {
    while ((UCSR0A & static_cast<uint8_t>(1U << UDRE0)) == 0U) {
    }
    UDR0 = static_cast<uint8_t>(c);
}

void uartPrint(const char* str) {
    while (*str != '\0') {
        uartPutChar(*str++);
    }
}

void uartPrintInt32(int32_t value) {
    char buf[12];
    uint8_t idx = 0;
    uint32_t mag = 0;

    if (value < 0) {
        uartPutChar('-');
        mag = static_cast<uint32_t>(-(value + 1)) + 1UL;
    } else {
        mag = static_cast<uint32_t>(value);
    }

    do {
        buf[idx++] = static_cast<char>('0' + (mag % 10UL));
        mag /= 10UL;
    } while (mag > 0UL);

    while (idx > 0U) {
        uartPutChar(buf[--idx]);
    }
}

void uartPrintFixed100(int32_t value, const char* unit) {
    if (value == pb::WeatherStation::kInvalidValue) {
        uartPrint("ERR");
        return;
    }
    if (value < 0 && value > -100) {
        uartPutChar('-');
    }
    const int32_t whole = value / 100;
    int32_t frac = value % 100;
    if (frac < 0) {
        frac = -frac;
    }

    uartPrintInt32(whole);
    uartPutChar('.');
    if (frac < 10) {
        uartPutChar('0');
    }
    uartPrintInt32(frac);
    uartPrint(unit);
}

}  // namespace

int main() {
    uartInit(9600UL);

    // Hardware TWI (PC4 = SDA, PC5 = SCL on ATmega328P)
    pb::AvrI2cBus i2cBus(F_CPU, 100000UL);
    // DS18B20 on PB0 (Arduino D8), DHT11 on PD2 (Arduino D2)
    pb::AvrOneWireBus oneWireBus(DDRB, PORTB, PINB, PB0);
    pb::AvrDigitalPin dhtPin(DDRD, PORTD, PIND, PD2);

    pb::OneWire oneWireSensor(oneWireBus, dhtPin);
    pb::I2c bmp280Sensor(i2cBus);
    pb::WeatherStation station(oneWireSensor, bmp280Sensor);

    station.init();

    while (true) {
        if (station.sample()) {
            const pb::WeatherSample& s = station.latest();
            uartPrint("T=");
            uartPrintFixed100(s.temperatureCentiC, " C | RH=");
            uartPrintFixed100(s.humidityCentiPct, " % | P=");
            uartPrintFixed100(s.pressurePa, " hPa\r\n");
        } else {
            uartPrint("Sensor read error\r\n");
        }
        _delay_ms(2000);
    }
}

#endif  // defined(__AVR__)