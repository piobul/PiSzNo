#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "Button.hpp"
#include "Lcd.hpp"
#include "SdCard.hpp"
#include "Timer.hpp"
#include "Uart.hpp"
#include "ff.h"

#include "pb/avr_bus.hpp"
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

// Wymagane przez avr-g++ dla klas z wirtualnymi destruktorami bez rdzenia Arduino.
void operator delete(void*) noexcept {}
void operator delete(void*, size_t) noexcept {}

extern uint8_t __heap_start;

Uart   uart;
Lcd    lcd;
Button button;
SdCard sdCard;  // Oczekiwana nazwa dla extern SdCard sdCard w diskio.cpp

ISR(BADISR_vect) {
    uart.println_P(PSTR("!!! BADISR !!!"));
    while (true) {}
}

FATFS   fs;
bool    fsMounted = false;
FRESULT lastFatErr = FR_OK;

pb::WeatherSample currentSample{};
uint32_t lastReadTime    = 0;
uint32_t alertStartTime  = 0;
bool showingAlert        = false;
bool showPressureOnLcd   = false;

namespace {

uint16_t freeRamBytes() {
    uint8_t topOfStack = 0;
    return static_cast<uint16_t>(
        reinterpret_cast<uintptr_t>(&topOfStack) -
        reinterpret_cast<uintptr_t>(&__heap_start));
}

void lcdPrint_P(const char* progmemStr) {
    char c;
    while ((c = static_cast<char>(pgm_read_byte(progmemStr++))) != '\0') {
        lcd.putChar(c);
    }
}

void fPuts_P(const char* progmemStr, FIL* file) {
    char buf[24];
    size_t i = 0U;
    char c;
    while ((c = static_cast<char>(pgm_read_byte(progmemStr++))) != '\0') {
        buf[i++] = c;
        if (i == sizeof(buf) - 1U) {
            buf[i] = '\0';
            f_puts(buf, file);
            i = 0U;
        }
    }
    if (i > 0U) {
        buf[i] = '\0';
        f_puts(buf, file);
    }
}

bool formatFixed100(char* dst, size_t dstSize, int32_t value) {
    if (value == pb::kInvalidValue || dstSize < 16U) {
        return false;
    }

    size_t pos = 0U;
    if (value < 0 && value > -100) {
        dst[pos++] = '-';
    }

    const int32_t whole = value / 100;
    int32_t frac = value % 100;
    if (frac < 0) {
        frac = -frac;
    }

    char tmp[12];
    uint8_t idx = 0U;
    uint32_t mag = 0UL;
    if (whole < 0) {
        dst[pos++] = '-';
        mag = static_cast<uint32_t>(-(whole + 1)) + 1UL;
    } else {
        mag = static_cast<uint32_t>(whole);
    }

    do {
        tmp[idx++] = static_cast<char>('0' + (mag % 10UL));
        mag /= 10UL;
    } while (mag > 0UL);

    while (idx > 0U) {
        dst[pos++] = tmp[--idx];
    }

    dst[pos++] = '.';
    dst[pos++] = static_cast<char>('0' + (frac / 10));
    dst[pos++] = static_cast<char>('0' + (frac % 10));
    dst[pos] = '\0';
    return true;
}

bool formatFixed10(char* dst, size_t dstSize, int32_t value) {
    if (value == pb::kInvalidValue || dstSize < 16U) {
        return false;
    }

    const int32_t tenths = (value >= 0) ? ((value + 5) / 10) : ((value - 5) / 10);
    size_t pos = 0U;
    if (tenths < 0 && tenths > -10) {
        dst[pos++] = '-';
    }

    const int32_t whole = tenths / 10;
    int32_t frac = tenths % 10;
    if (frac < 0) {
        frac = -frac;
    }

    char tmp[12];
    uint8_t idx = 0U;
    uint32_t mag = 0UL;
    if (whole < 0) {
        dst[pos++] = '-';
        mag = static_cast<uint32_t>(-(whole + 1)) + 1UL;
    } else {
        mag = static_cast<uint32_t>(whole);
    }

    do {
        tmp[idx++] = static_cast<char>('0' + (mag % 10UL));
        mag /= 10UL;
    } while (mag > 0UL);

    while (idx > 0U) {
        dst[pos++] = tmp[--idx];
    }

    dst[pos++] = '.';
    dst[pos++] = static_cast<char>('0' + frac);
    dst[pos] = '\0';
    return true;
}

void uartPrintFixed100(int32_t value, const char* unitProgmem) {
    char buf[16];
    if (!formatFixed100(buf, sizeof(buf), value)) {
        uart.print_P(PSTR("BLAD"));
        return;
    }
    uart.print(buf);
    uart.print_P(unitProgmem);
}

void sendReportToPC(const pb::WeatherSample& s) {
    // Bez prefiksu czasu — znacznik czasu nadaje serwer Linux (network/server/uart_reader.cpp).
    uart.print_P(PSTR("DHT11: "));
    uartPrintFixed100(s.dht11TempCentiC, PSTR(" C"));
    uart.print_P(PSTR(", "));
    uartPrintFixed100(s.humidityCentiPct, PSTR("%"));
    uart.print_P(PSTR(" | Sonda: "));
    uartPrintFixed100(s.ds18b20TempCentiC, PSTR(" C"));
    uart.print_P(PSTR(" | BMP280: "));
    uartPrintFixed100(s.pressurePa, PSTR(" hPa"));
    uart.println();
}

void updateLcdDisplay(const pb::WeatherSample& s) {
    if (showingAlert) {
        if (Timer::millis() - alertStartTime < 1500UL) {
            return;
        }
        showingAlert = false;
        lcd.clear();
    }

    char valBuf[16];

    lcd.setCursor(0, 0);
    if (s.dht11TempCentiC != pb::kInvalidValue && s.humidityCentiPct != pb::kInvalidValue) {
        lcdPrint_P(PSTR("Pow:"));
        if (formatFixed10(valBuf, sizeof(valBuf), s.dht11TempCentiC)) {
            lcd.print(valBuf);
        }
        lcd.putChar(static_cast<char>(223));
        lcdPrint_P(PSTR("C "));
        lcd.printInt((s.humidityCentiPct + 50) / 100);
        lcdPrint_P(PSTR("%  "));
    } else {
        lcdPrint_P(PSTR("DHT11: Blad!    "));
    }

    lcd.setCursor(0, 1);
    if (!showPressureOnLcd) {
        if (s.ds18b20TempCentiC != pb::kInvalidValue) {
            lcdPrint_P(PSTR("Sonda: "));
            if (formatFixed100(valBuf, sizeof(valBuf), s.ds18b20TempCentiC)) {
                lcd.print(valBuf);
            }
            lcd.putChar(static_cast<char>(223));
            lcdPrint_P(PSTR("C  "));
        } else {
            lcdPrint_P(PSTR("Sonda: Brak!    "));
        }
    } else {
        if (s.pressurePa != pb::kInvalidValue) {
            lcdPrint_P(PSTR("P: "));
            if (formatFixed100(valBuf, sizeof(valBuf), s.pressurePa)) {
                lcd.print(valBuf);
            }
            lcdPrint_P(PSTR(" hPa  "));
        } else {
            lcdPrint_P(PSTR("BMP280: Brak!   "));
        }
    }
}

void showLcdAlertP(const char* line1P, const char* line2, bool line2IsProgmem) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcdPrint_P(line1P);
    lcd.setCursor(0, 1);
    if (line2IsProgmem) {
        lcdPrint_P(line2);
    } else {
        lcd.print(line2);
    }
    showingAlert = true;
    alertStartTime = Timer::millis();
}

void filePutFixed100(FIL* file, int32_t value, const char* unitProgmem, char* buf, size_t bufSize) {
    if (!formatFixed100(buf, bufSize, value)) {
        fPuts_P(PSTR("ERR"), file);
        return;
    }
    f_puts(buf, file);
    fPuts_P(unitProgmem, file);
}

bool appendMeasurementToTxt(const pb::WeatherSample& s) {
    if (!fsMounted) {
        lastFatErr = f_mount(&fs, "", 1);
        if (lastFatErr != FR_OK) {
            return false;
        }
        fsMounted = true;
    }

    char fileName[12];
    strcpy_P(fileName, PSTR("pomiary.txt"));

    FIL file;
    lastFatErr = f_open(&file, fileName, FA_OPEN_APPEND | FA_WRITE);
    if (lastFatErr != FR_OK) {
        fsMounted = false;
        return false;
    }

    char buf[24];
    Timer::getDateTime(buf, sizeof(buf));
    fPuts_P(PSTR("["), &file);
    f_puts(buf, &file);
    fPuts_P(PSTR("] DHT11: "), &file);
    filePutFixed100(&file, s.dht11TempCentiC, PSTR(" C"), buf, sizeof(buf));
    fPuts_P(PSTR(", "), &file);
    filePutFixed100(&file, s.humidityCentiPct, PSTR("%"), buf, sizeof(buf));
    fPuts_P(PSTR(" | Sonda: "), &file);
    filePutFixed100(&file, s.ds18b20TempCentiC, PSTR(" C"), buf, sizeof(buf));
    fPuts_P(PSTR(" | BMP280: "), &file);
    filePutFixed100(&file, s.pressurePa, PSTR(" hPa"), buf, sizeof(buf));
    fPuts_P(PSTR("\r\n"), &file);

    lastFatErr = f_close(&file);
    return (lastFatErr == FR_OK);
}

}  // namespace

ISR(TIMER0_COMPA_vect) {
    Timer::counter()++;
}

int main() {
    const uint8_t resetFlags = MCUSR;
    MCUSR = 0;

    Timer::init();
    uart.init(9600UL);
    lcd.init();
    button.init();

    // Bezpieczeństwo dla BME280/BMP280 (3,3 V bez konwertera): wyłączone pull-upy 5 V na PC4/PC5.
    DDRC  &= static_cast<uint8_t>(~((1U << PC4) | (1U << PC5)));
    PORTC &= static_cast<uint8_t>(~((1U << PC4) | (1U << PC5)));

    pb::AvrI2cBus i2cBus(F_CPU, 50000UL);
    pb::AvrOneWireBus oneWireBus(DDRC, PORTC, PINC, PC2);  // DS18B20
    pb::AvrDigitalPin dhtPin(DDRD, PORTD, PIND, PD3);      // DHT11

    pb::OneWire oneWireSensor(oneWireBus, dhtPin);
    pb::I2c bmp280Sensor(i2cBus);
    pb::WeatherStation station(oneWireSensor, bmp280Sensor);
    station.init();

    uart.print_P(PSTR("=== Start (MCUSR="));
    uart.printInt(resetFlags);
    uart.print_P(PSTR(", freeRAM="));
    uart.printInt(freeRamBytes());
    uart.println_P(PSTR(") ==="));

    lcd.setCursor(0, 0);
    lcdPrint_P(PSTR("ATmega328PB AVR"));
    lcd.setCursor(0, 1);
    lcdPrint_P(PSTR("Start systemu..."));

    uart.println_P(PSTR("[2] przed f_mount"));
    lastFatErr = f_mount(&fs, "", 1);
    uart.println_P(PSTR("[3] po f_mount"));

    if (lastFatErr == FR_OK) {
        fsMounted = true;
        uart.println_P(PSTR("[SD] Karta FAT32 OK."));
    } else {
        fsMounted = false;
        uart.print_P(PSTR("[SD] Blad FAT32 przy starcie: "));
        uart.printInt(static_cast<int32_t>(lastFatErr));
        uart.println();
    }

    currentSample = station.sample() ? station.latest() : pb::WeatherSample{};
    sendReportToPC(currentSample);
    lcd.clear();
    updateLcdDisplay(currentSample);
    lastReadTime = Timer::millis();

    while (true) {
        const uint32_t now = Timer::millis();

        if (now - lastReadTime >= 2000UL) {
            lastReadTime = now;
            currentSample = station.sample() ? station.latest() : pb::WeatherSample{};
            showPressureOnLcd = !showPressureOnLcd;
            sendReportToPC(currentSample);
            updateLcdDisplay(currentSample);
        } else if (showingAlert) {
            updateLcdDisplay(currentSample);
        }

        if (button.wasPressed()) {
            uart.println_P(PSTR("[BTN] Zapis do pomiary.txt..."));

            if (appendMeasurementToTxt(currentSample)) {
                uart.println_P(PSTR("[SD] Zapisano pomyslnie!"));
                showLcdAlertP(PSTR("Zapisano!"), PSTR("Plik:pomiary.txt"), true);
            } else {
                uart.print_P(PSTR("[SD] Blad! FAT: "));
                uart.printInt(static_cast<int32_t>(lastFatErr));
                uart.print_P(PSTR(" SPI: "));
                uart.printInt(sdCard.getLastError());
                uart.println();

                char errBuf[17];
                snprintf_P(errBuf, sizeof(errBuf), PSTR("Err FAT:%d SPI:%u"),
                           static_cast<int>(lastFatErr),
                           static_cast<unsigned>(sdCard.getLastError()));
                showLcdAlertP(PSTR("Blad zapisu SD!"), errBuf, false);
            }
        }
    }
}