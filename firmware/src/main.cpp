#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/io.h>
#include <stddef.h>
#include <stdint.h>
#include <util/delay.h>

#include "pb/avr_bus.hpp"
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

// Wymagane przez avr-g++ dla klas z wirtualnymi destruktorami bez rdzenia Arduino (brak sterty).
void operator delete(void*) noexcept {}
void operator delete(void*, size_t) noexcept {}

namespace {

void uartInit(uint32_t baud) {
#if defined(UBRR0H) && defined(UBRR0L) && defined(UCSR0B) && defined(UCSR0C)
    const uint16_t ubrr = static_cast<uint16_t>((F_CPU / (16UL * baud)) - 1UL);
    UBRR0H = static_cast<uint8_t>(ubrr >> 8U);
    UBRR0L = static_cast<uint8_t>(ubrr & 0xFFU);
    UCSR0B = static_cast<uint8_t>(1U << TXEN0);
    UCSR0C = static_cast<uint8_t>((1U << UCSZ01) | (1U << UCSZ00));
#else
    (void)baud;
#endif
}

void uartPutChar(char c) {
#if defined(UCSR0A) && defined(UDR0)
    while ((UCSR0A & static_cast<uint8_t>(1U << UDRE0)) == 0U) {
    }
    UDR0 = static_cast<uint8_t>(c);
#else
    (void)c;
#endif
}

void uartPrint(const char* str) {
    while (*str != '\0') {
        uartPutChar(*str++);
    }
}

void uartPrintInt32(int32_t value) {
    char buf[12];
    uint8_t idx = 0U;
    uint32_t mag = 0UL;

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
    if (value == pb::kInvalidValue) {
        uartPrint("BLAD");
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

void uartPrintSample(const pb::WeatherSample& s) {
    uartPrint("DHT11: ");
    uartPrintFixed100(s.dht11TempCentiC, " C");
    uartPrint(", ");
    uartPrintFixed100(s.humidityCentiPct, "%");
    uartPrint(" | Sonda: ");
    uartPrintFixed100(s.ds18b20TempCentiC, " C");
    uartPrint(" | BMP280: ");
    uartPrintFixed100(s.pressurePa, " hPa");
    uartPrint("\r\n");
}

}  // namespace

int main() {
    uartInit(9600UL);

    // Bezpieczeństwo dla BMP280 (3,3 V bez konwertera): wyłączone pull-upy 5 V na PC4/PC5 (open-drain dla TWI0).
    DDRC  &= static_cast<uint8_t>(~((1U << PC4) | (1U << PC5)));
    PORTC &= static_cast<uint8_t>(~((1U << PC4) | (1U << PC5)));

    // TWI0 na ATmega328PB: PC4 = SDA0, PC5 = SCL0.
    // Jeśli przy przewodach bez konwertera pojawią się błędy odczytu, zmniejsz prędkość do 50000UL.
    pb::AvrI2cBus i2cBus(F_CPU, 100000UL);

    // Piny zgodne z design-lab/week-3.
    pb::AvrOneWireBus oneWireBus(DDRC, PORTC, PINC, PC2);  // DS18B20
    pb::AvrDigitalPin dhtPin(DDRD, PORTD, PIND, PD3);      // DHT11

    pb::OneWire oneWireSensor(oneWireBus, dhtPin);
    // Domyślny adres BMP280 to 0x76 (SDO -> GND); jeśli SDO jest na 3,3 V, przekaż adres 0x77.
    pb::I2c bmp280Sensor(i2cBus);
    pb::WeatherStation station(oneWireSensor, bmp280Sensor);

    station.init();

    while (true) {
        if (station.sample()) {
            uartPrintSample(station.latest());
        } else {
            uartPrint("DHT11: BLAD, BLAD | Sonda: BLAD | BMP280: BLAD\r\n");
        }
        _delay_ms(2000.0);
    }
}